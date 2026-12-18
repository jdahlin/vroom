/*
 * The vlink-pe-bad suite: corrupt COFF objects, archives and import records fail cleanly in
 * vlink's PE linker (src/test/vlink-pe-bad, the old src/scripts/vlink-pe-bad.py).
 *
 * The good inputs are checked in: a COFF x86-64 object (functions, data, BSS, a COMDAT, relocations
 * of several types, a weak external), a GNU and a Microsoft archive holding it and a short import
 * record.  Collection writes one file per corruption (a field at a time, then random bytes from a
 * fixed seed) into OUTDIR/vlink-pe-bad-inputs; each is linked in process (ld::ld_main, -m i386pep).
 * It must link or fail with an "error:" line; a crash takes this process down, which the asan job
 * shows as the sanitizer's report.  The unchanged inputs must link.
 */
#include "collect.h"
#include "port/tree.h"
#include <algorithm>
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct Bytes {
    uint8_t *data = nullptr;
    size_t size = 0;
};

Bytes bytes_read(const char *path)
{
    Bytes b;
    size_t n = 0;
    char *text = file_text(path, &n);
    b.data = static_cast<uint8_t *>(malloc(std::max<size_t>(n, 1)));
    if (n)
        memcpy(b.data, text, n);
    free(text);
    b.size = n;
    return b;
}

uint64_t field(const Bytes &b, size_t offset, int width)
{
    uint64_t v = 0;
    for (int i = 0; i < width && offset + static_cast<size_t>(i) < b.size; i++)
        v |= static_cast<uint64_t>(b.data[offset + static_cast<size_t>(i)])
             << (8 * i);
    return v;
}

/* a copy with the little-endian value at offset (the width's bytes; past the end: unchanged) */
Bytes put(const Bytes &b, size_t offset, int width, uint64_t value)
{
    Bytes r;
    r.size = b.size;
    r.data = static_cast<uint8_t *>(malloc(std::max<size_t>(b.size, 1)));
    memcpy(r.data, b.data, b.size);
    for (int i = 0; i < width && offset + static_cast<size_t>(i) < r.size; i++)
        r.data[offset + static_cast<size_t>(i)] =
            static_cast<uint8_t>(value >> (8 * i));
    return r;
}

Bytes prefix(const Bytes &b, size_t n)
{
    Bytes r = put(b, 0, 0, 0);
    r.size = std::min(n, r.size);
    return r;
}

/* the bytes of `with` over the ones at offset */
Bytes patch(const Bytes &b, size_t offset, const char *with, size_t n)
{
    Bytes r = put(b, 0, 0, 0);
    for (size_t i = 0; i < n && offset + i < r.size; i++)
        r.data[offset + i] = static_cast<uint8_t>(with[i]);
    return r;
}

struct Generator {
    char *directory = nullptr;
    Collected *out = nullptr;
    const Options *options = nullptr;
    const char *object_path = nullptr;
    int count = 0;
};

void emit(Generator *g, const char *kind, const char *name, const Bytes &b,
          bool import_record)
{
    bool archive = b.size >= 2 && b.data[0] == '!' && b.data[1] == '<';
    const char *extension = ".o";
    if (archive)
        extension = ".a";
    char *file = text_format("%s-%s%s", kind, name, extension);
    char *path = text_format("%s/%s", g->directory, file);
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(b.data, 1, b.size, f);
        fclose(f);
    }
    free(b.data);
    Case &c = case_add(g->out, "vlink-pe-bad", text_format("%s-%s", kind, name),
                       path, *g->options, true);
    c.cwd = g->directory;
    for (char *q = c.id; *q; q++)
        if (*q == '.')
            *q = '_';
    Array<char *> argv;
    for (const char *a :
         {"vlink", "-m", "i386pep", "--entry", "start", "--subsystem",
          "console", "-u", "start", "--require-defined", "start"})
        argv.add() = text_dup(a);
    argv.add() = text_dup(file);
    if (import_record)
        argv.add() = text_dup("x.o");
    argv.add() = text_dup("-o");
    argv.add() = text_dup("@OBJECT@");
    Probe &p = probe_add(&c, argv.v, argv.n, nullptr);
    p.link = true;
    p.checks = check_links_or_errors;
    g->count++;
}

char *label(const char *prefix, uint64_t a, const char *what)
{
    return text_format("%s%d-%s", prefix, static_cast<int>(a), what);
}

char *label2(uint64_t a, uint64_t b, const char *what)
{
    return text_format("sec%d-rel%d-%s", static_cast<int>(a),
                       static_cast<int>(b), what);
}

/* xorshift64: a fixed seed gives the same inputs on every run */
struct Random {
    uint64_t state = 0x9e3779b97f4a7c15ull;
    uint64_t next()
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state;
    }
};

void object_cases(Generator *g, const Bytes &o)
{
    const uint64_t nsec = field(o, 2, 2);
    const uint64_t symptr = field(o, 8, 4);
    const uint64_t nsym = field(o, 12, 4);
    emit(g, "obj", "truncated", prefix(o, o.size / 2), false);
    emit(g, "obj", "header-only", prefix(o, 20), false);
    emit(g, "obj", "nsections-huge", put(o, 2, 2, 0xfffe), false);
    emit(g, "obj", "symptr-past-end", put(o, 8, 4, o.size + 100), false);
    emit(g, "obj", "nsym-huge", put(o, 12, 4, 0x7fffffff), false);
    emit(g, "obj", "nsym-wrap", put(o, 12, 4, 0xffffffff), false);
    emit(g, "obj", "opthdr-huge", put(o, 16, 2, 0xffff), false);
    const size_t strtab = symptr + 18 * nsym;
    emit(g, "obj", "strtab-size-huge", put(o, strtab, 4, 0xfffffff0), false);
    emit(g, "obj", "strtab-size-small", put(o, strtab, 4, 2), false);
    for (uint64_t k = 0; k < nsec; k++) {
        const size_t h = 20 + 40 * k;
        emit(g, "obj", label("sec", k, "rawptr"),
             put(o, h + 20, 4, o.size + 4096), false);
        emit(g, "obj", label("sec", k, "rawsize"),
             put(o, h + 16, 4, 0x7ffffff0), false);
        emit(g, "obj", label("sec", k, "relptr"), put(o, h + 24, 4, o.size - 2),
             false);
        emit(g, "obj", label("sec", k, "nreloc"), put(o, h + 32, 2, 0xffff),
             false);
        Bytes overflow = put(o, h + 32, 2, 0xffff);
        emit(g, "obj", label("sec", k, "nreloc-ovfl"),
             put(overflow, h + 36, 4, field(o, h + 36, 4) | 0x01000000), false);
        free(overflow.data);
        emit(g, "obj", label("sec", k, "longname"), patch(o, h, "/9999999", 8),
             false);
        emit(g, "obj", label("sec", k, "longname-bad"),
             patch(o, h, "/x1\0\0\0\0\0", 8), false);
        emit(g, "obj", label("sec", k, "base64name"),
             patch(o, h, "//AAAAAA", 8), false);
        emit(g, "obj", label("sec", k, "align"),
             put(o, h + 36, 4, field(o, h + 36, 4) | 0x00f00000), false);
        const uint64_t nrel = field(o, h + 32, 2);
        const uint64_t relptr = field(o, h + 24, 4);
        for (uint64_t r = 0; r < nrel && r < 3; r++) {
            const size_t e = relptr + 10 * r;
            emit(g, "obj", label2(k, r, "symidx"), put(o, e + 4, 4, nsym + 7),
                 false);
            emit(g, "obj", label2(k, r, "offset"), put(o, e, 4, 0xfffffff0),
                 false);
            emit(g, "obj", label2(k, r, "type"), put(o, e + 8, 2, 0x7f), false);
            uint64_t size = field(o, h + 16, 4);
            if (size >= 2)
                size -= 2;
            else
                size = 0;
            emit(g, "obj", label2(k, r, "at-end"), put(o, e, 4, size), false);
        }
    }
    for (uint64_t i = 0; i < nsym;) {
        const size_t e = symptr + 18 * i;
        const uint64_t naux = field(o, e + 17, 1);
        emit(g, "obj", label("sym", i, "section"), put(o, e + 12, 2, nsec + 3),
             false);
        emit(g, "obj", label("sym", i, "section-neg"),
             put(o, e + 12, 2, 0xfffb), false);
        emit(g, "obj", label("sym", i, "naux"), put(o, e + 17, 1, 0xff), false);
        Bytes zero = put(o, e, 4, 0);
        emit(g, "obj", label("sym", i, "name"), put(zero, e + 4, 4, 0x7ffffff0),
             false);
        free(zero.data);
        if (naux && field(o, e + 16, 1) == 3) {
            emit(g, "obj", label("sym", i, "assoc"),
                 put(o, e + 18 + 12, 2, 0x7fff), false);
            emit(g, "obj", label("sym", i, "select"), put(o, e + 18 + 14, 1, 9),
                 false);
        }
        if (field(o, e + 16, 1) == 105)
            emit(g, "obj", label("sym", i, "weak-tag"),
                 put(o, e + 18, 4, nsym + 9), false);
        i += 1 + naux;
    }
}

void archive_cases(Generator *g, const char *kind, const Bytes &a)
{
    emit(g, kind, "ar-truncated", prefix(a, a.size / 2), false);
    emit(g, kind, "ar-magic-only", prefix(a, 8), false);
    emit(g, kind, "ar-member-size", patch(a, 8 + 48, "9999999999", 10), false);
    emit(g, kind, "ar-member-size-garbage", patch(a, 8 + 48, "12x4567890", 10),
         false);
    emit(g, kind, "ar-fmag", patch(a, 8 + 58, "xx", 2), false);
    /* the first member is the symbol table: corrupt its counts and offsets */
    emit(g, kind, "ar-symtab-count", patch(a, 68, "\xff\xff\xff\x7f", 4),
         false);
    emit(g, kind, "ar-symtab-offset", patch(a, 72, "\x7f\xff\xff\xf0", 4),
         false);
    emit(g, kind, "ar-longname", patch(a, 8 + 60 + 1, "999", 3), false);
}

void import_cases(Generator *g, const Bytes &m)
{
    emit(g, "import", "imp-truncated", prefix(m, 10), false);
    emit(g, "import", "imp-sizeofdata", put(m, 12, 4, 0x7fffffff), true);
    Bytes no_nul = put(m, 0, 0, 0);
    for (size_t i = 20; i < no_nul.size; i++)
        if (!no_nul.data[i])
            no_nul.data[i] = 'x';
    emit(g, "import", "imp-no-nul", no_nul, true);
    emit(g, "import", "imp-nametype", put(m, 18, 2, 7 << 2), true);
    emit(g, "import", "imp-machine", put(m, 6, 2, 0x14c), true);
}

void collect_vlink_pe_bad(const Host &h, const Options &o, Collected *out)
{
    char *source = text_format("%s/src/test/vlink-pe-bad", h.source_root);
    char *directory = text_format("%s/vlink-pe-bad-inputs", o.out_directory);
    if (!port::tree_remove(directory) || !port::tree_make(directory) ||
        !port::file_copy(text_format("%s/x.o", source),
                         text_format("%s/x.o", directory)))
        return;
    Generator g = {.directory = directory, .out = out, .options = &o};
    const Bytes object = bytes_read(text_format("%s/x.o", source));
    const Bytes gnu = bytes_read(text_format("%s/g.a", source));
    const Bytes coff = bytes_read(text_format("%s/c.a", source));
    const Bytes import = bytes_read(text_format("%s/imp.bin", source));
    /* the unchanged inputs link (an archive with -u start pulling the object) */
    emit(&g, "good", "obj", put(object, 0, 0, 0), false);
    emit(&g, "good", "gnu-ar", put(gnu, 0, 0, 0), false);
    emit(&g, "good", "coff-ar", put(coff, 0, 0, 0), false);
    for (int i = out->cases.n - 3; i < out->cases.n; i++)
        out->cases[i].probes[0].checks = check_silent;
    object_cases(&g, object);
    archive_cases(&g, "gnu", gnu);
    archive_cases(&g, "coff", coff);
    import_cases(&g, import);
    /* random bytes of a fixed seed: 1 to 8 changed in one of the four inputs */
    Random random;
    const std::array<const Bytes *, 4> sources = {&object, &gnu, &coff,
                                                  &import};
    for (int k = 0; k < 300; k++) {
        const Bytes &s = *sources[random.next() % sources.size()];
        Bytes b = put(s, 0, 0, 0);
        for (uint64_t i = 1 + random.next() % 8; i; i--)
            b.data[random.next() % b.size] =
                static_cast<uint8_t>(random.next());
        emit(&g, "random", text_format("r%d", k), b, false);
    }
}

Suite vlink_pe_bad_suite = {.name = "vlink-pe-bad",
                            .covers = "src/ld src/test/vlink-pe-bad",
                            .about =
                                "corrupt COFF objects, archives and import "
                                "records: vlink -m i386pep fails cleanly",
                            .collect = collect_vlink_pe_bad,
                            .snapshot = true};
SuiteRegistration vlink_pe_bad_registration(&vlink_pe_bad_suite);

} // namespace

} // namespace vtest_suite
