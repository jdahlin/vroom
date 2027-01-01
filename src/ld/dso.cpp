/*
 * Shared objects as inputs (x86-64 and arm64 dynamic executables): part of the ELF linker,
 * run before symbol resolution.
 *
 *   - an ELF ET_DYN input is read for its .dynsym (defined globals, their
 *     version from .gnu.version and .gnu.version_d) and DT_SONAME; it adds no
 *     sections;
 *   - a global no object defines is looked up in the shared objects in
 *     command-line order (the first definition wins, a hidden version
 *     never does): it stays GS_UNDEF with dso1/dsym naming that definition,
 *     and becomes an imported symbol (PLT, GOT or a copy; dyn.inc);
 *   - a text input is a GNU ld script: GROUP, INPUT and AS_NEEDED name files
 *     (absolute paths or -lNAME), as glibc's libc.so does.
 */
module;

#include "common/bytes.h"
#include "common/attributes.h"
#include <bit>
#include <stdarg.h>
#include <algorithm>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

static constexpr auto sht_gnu_verdef = 0x6ffffffdu;
static constexpr auto sht_gnu_versym = 0x6fffffffu;
static constexpr auto sht_dynsym = 11u;
static constexpr auto sht_dynamic = 6u;

namespace ld
{

static void dso_tab_put(ld::Context *ctx, const char *name, uint32_t d,
                        uint32_t idx)
{
    /* (an earlier object's definition wins) */
    ctx->dso.symbols.try_emplace(ld::name_key(name), {.dso = d, .idx = idx});
}

const ld::DsoSym *dso_lookup(ld::Context *ctx, const char *name)
{
    if (ctx->dso.symbols.empty())
        return nullptr;
    auto at = ctx->dso.symbols.find(ld::name_key(name));
    if (at == ctx->dso.symbols.end())
        return nullptr;
    return &at->second;
}

/* a defined, exported .dynsym entry of its default version */
bool dso_sym_def(const ld::Dso *d, uint32_t k)
{
    const ld::ElfSymbol *y = &d->dsym[k];
    uint8_t bind = y->st_info >> 4;

    if (y->st_shndx == ld::ShnUndef ||
        (bind != ld::StbGlobal && bind != ld::StbWeak &&
         bind != 10 /* GNU_UNIQUE */))
        return false;
    if ((y->st_other & 3) == ld::StvHidden ||
        (y->st_other & 3) == ld::StvInternal)
        return false;
    if (d->versym && (d->versym[k] & 0x8000))
        return false; /* a non-default version (foo@V): only a versioned reference binds it */
    return true;
}

/* an undefined .dynsym entry that names no version (`f@V` is another name to lld) */
bool dso_sym_undefined(const ld::Dso *d, uint32_t k)
{
    return d->dsym[k].st_shndx == ld::ShnUndef &&
           (!d->versym || d->versym[k] <= 1);
}

const char *dso_vername(const ld::Dso *d, uint32_t k)
{
    if (!d->versym)
        return nullptr;
    uint16_t v = d->versym[k] & 0x7fff;

    if (v >= 2 && v < d->nver) {
        return d->vername[v];
    }
    return nullptr;
}

VFORMAT(2, 3)
static bool dso_invalid(ld::Context *ctx, const char *fmt, ...)
{
    va_list ap{};

    va_start(ap, fmt);
    ld::diagnostic_report(&ctx->diagnostics, "error", fmt, ap);
    va_end(ap);
    return false;
}

/* read an ET_DYN input; false (with an error) when it is not a usable one */
static bool dso_read(ld::Context *ctx, ld::Dso *d)
{
    const uint8_t *b = d->buf;
    uint64_t n = d->size;
    const auto *eh = common::object_at<const ld::ElfFileHeader>(b);

    if (eh->e_machine != 62 && eh->e_machine != 183)
        return dso_invalid(
            ctx, "%s: shared objects are supported for x86-64 and arm64 only",
            d->path);
    d->machine = eh->e_machine;
    if (eh->e_shoff == 0 || eh->e_shentsize != sizeof(ld::ElfSectionHeader) ||
        eh->e_shoff % 8 ||
        !common::checked_range(eh->e_shoff,
                               static_cast<uint64_t>(eh->e_shnum) *
                                   sizeof(ld::ElfSectionHeader),
                               n))
        return dso_invalid(ctx, "%s: invalid section header table", d->path);
    const auto *sh =
        common::object_at<const ld::ElfSectionHeader>(b + eh->e_shoff);
    uint32_t nsh = eh->e_shnum;
    const ld::ElfSectionHeader *ds = nullptr, *vs = nullptr, *vd = nullptr,
                               *dy = nullptr;

    for (uint32_t s = 0; s < nsh; s++) {
        if (sh[s].sh_type != ld::ShtNobits && sh[s].sh_type != ld::ShtNull &&
            !common::checked_range(sh[s].sh_offset, sh[s].sh_size, n))
            return dso_invalid(ctx,
                               "%s: section %u goes past the end of the file",
                               d->path, s);
        if (sh[s].sh_type == sht_dynsym)
            ds = &sh[s];
        else if (sh[s].sh_type == sht_gnu_versym)
            vs = &sh[s];
        else if (sh[s].sh_type == sht_gnu_verdef)
            vd = &sh[s];
        else if (sh[s].sh_type == sht_dynamic)
            dy = &sh[s];
    }
    if (!ds)
        return true; /* no symbols: only DT_NEEDED (if any symbol were used) */
    if (ds->sh_offset % 8 || ds->sh_size % sizeof(ld::ElfSymbol) ||
        ds->sh_link >= nsh || sh[ds->sh_link].sh_type != ld::ShtStrtab)
        return dso_invalid(ctx, "%s: invalid .dynsym", d->path);
    d->dsym = common::object_at<const ld::ElfSymbol>(b + ds->sh_offset);
    d->ndsym = static_cast<uint32_t>(ds->sh_size / sizeof(ld::ElfSymbol));
    d->dstr = common::object_at<const char>(b) + sh[ds->sh_link].sh_offset;
    d->dstrsz = sh[ds->sh_link].sh_size;
    if (!d->dstrsz || d->dstr[d->dstrsz - 1])
        return dso_invalid(ctx, "%s: invalid .dynstr", d->path);
    for (uint32_t k = 0; k < d->ndsym; k++)
        if (d->dsym[k].st_name >= d->dstrsz)
            return dso_invalid(ctx, "%s: invalid symbol name offset", d->path);
    if (vs) {
        if (vs->sh_offset % 2 ||
            vs->sh_size != static_cast<uint64_t>(d->ndsym) * 2)
            return dso_invalid(ctx, "%s: invalid .gnu.version", d->path);
        d->versym = common::object_at<const uint16_t>(b + vs->sh_offset);
    }
    if (vd) {
        /* Verdef: version, flags, ndx, cnt (2 each), hash, aux, next (4 each); Verdaux: name, next */
        uint64_t off = 0;
        uint32_t maxndx = 1;

        for (uint32_t pass = 0; pass < 2; pass++) {
            off = 0;
            for (uint32_t c = 0; c < vd->sh_info && c < 0x8000; c++) {
                if (!common::checked_range(off, 20, vd->sh_size))
                    return dso_invalid(ctx, "%s: invalid .gnu.version_d",
                                       d->path);
                const uint8_t *e = b + vd->sh_offset + off;
                uint16_t ndx = 0;
                uint32_t aux = common::vbytes_load_u32(e + 12),
                         next = common::vbytes_load_u32(e + 16);

                memcpy(&ndx, e + 4, 2);
                ndx &= 0x7fff;
                if (pass == 0) {
                    maxndx = std::max<uint32_t>(ndx, maxndx);
                } else {
                    if (!common::checked_range(off + aux, 8, vd->sh_size))
                        return dso_invalid(ctx, "%s: invalid .gnu.version_d",
                                           d->path);
                    uint32_t nm = common::vbytes_load_u32(e + aux);

                    if (nm >= d->dstrsz)
                        return dso_invalid(ctx, "%s: invalid version name",
                                           d->path);
                    d->vername[ndx] = d->dstr + nm;
                }
                if (!next)
                    break;
                off += next;
            }
            if (pass == 0) {
                d->nver = maxndx + 1;
                d->vername = static_cast<const char **>(
                    ld::region_alloc(d->nver * sizeof(char *)));
                memset(d->vername, 0, d->nver * sizeof(char *));
            }
        }
    }
    if (dy && dy->sh_size % 16 == 0 && dy->sh_offset % 8 == 0)
        for (uint64_t k = 0; k < dy->sh_size / 16; k++) {
            const uint8_t *e = b + dy->sh_offset + 16 * k;
            uint64_t tag = 0, val = 0;

            memcpy(&tag, e, 8);
            memcpy(&val, e + 8, 8);
            if (tag == 0)
                break;
            if (tag == 14 /* DT_SONAME */ && val < d->dstrsz)
                d->soname = d->dstr + val;
        }
    return true;
}

void dso_add(ld::Context *ctx, const char *path, const uint8_t *buf,
             size_t size, bool as_needed)
{
    auto *d = static_cast<ld::Dso *>(ld::region_alloc(sizeof(ld::Dso)));

    memset(static_cast<void *>(d), 0, sizeof *d);
    d->path = path;
    d->buf = buf;
    d->size = size;
    d->as_needed = as_needed;
    if ((std::bit_cast<uintptr_t>(buf) & 7)) {
        auto *c = static_cast<uint8_t *>(ld::region_alloc(size));

        memcpy(c, buf, size);
        d->buf = c;
    }
    if (!ld::dso_read(ctx, d))
        return;
    d->identity = d->soname;
    if (!d->identity)
        d->identity = path;
    /* one named again is not read again, as lld (-lc twice): only its --no-as-needed counts */
    for (ld::Dso *before : ctx->dso.dsos)
        if (!strcmp(before->identity, d->identity)) {
            before->as_needed = before->as_needed && as_needed;
            return;
        }
    if (!d->soname) {
        const char *sl = strrchr(path, '/');

        if (sl) {
            d->soname = sl + 1;
        } else {
            d->soname = path;
        }
    }
    uint32_t di = ctx->dso.dsos.size();

    ctx->dso.dsos.push_back(d);
    for (uint32_t k = 1; k < d->ndsym; k++)
        if (ld::dso_sym_def(d, k))
            ld::dso_tab_put(ctx, d->dstr + d->dsym[k].st_name, di, k);
}

/* ---- GNU ld scripts as inputs (libc.so: GROUP ( libc.so.6 libc_nonshared.a AS_NEEDED ( ld.so ) )) ---- */

static bool is_input_script(const uint8_t *b, size_t n)
{
    if (n >= 4 && !memcmp(b, "\177ELF", 4))
        return false;
    if (n >= 8 && (!memcmp(b, "!<arch>\n", 8) || !memcmp(b, "!<thin>\n", 8)))
        return false;
    for (size_t i = 0; i < n && i < 256; i++)
        if (!b[i] || (b[i] < 32 && !isspace(b[i])))
            return false;
    return true;
}

static bool is_below_sysroot(const ld::Context *ctx, const char *path)
{
    const char *sysroot = ctx->options.sysroot;
    if (!sysroot || !*sysroot)
        return false;
    size_t n = strlen(sysroot);
    while (n && sysroot[n - 1] == '/')
        n--;
    return !strncmp(path, sysroot, n) && path[n] == '/';
}

static void expand_script(ld::Context *ctx, ld::InputVector *outv,
                          const ld::InputArgument &in, const char *t, size_t n,
                          int depth)
{
    const char *path = in.path;
    const char *p = t, *e = t + n;
    int as_needed_depth = -1, paren = 0;

    while (p < e) {
        if (isspace(static_cast<unsigned char>(*p)) || *p == ',') {
            p++;
            continue;
        }
        if (p + 1 < e && p[0] == '/' && p[1] == '*') {
            const char *c = p + 2;

            while (c + 1 < e && !(c[0] == '*' && c[1] == '/'))
                c++;
            if (c + 2 <= e) {
                p = c + 2;
            } else {
                p = e;
            }
            continue;
        }
        if (*p == '(') {
            paren++;
            p++;
            continue;
        }
        if (*p == ')') {
            if (paren == as_needed_depth)
                as_needed_depth = -1;
            paren--;
            p++;
            continue;
        }
        const char *w = p;

        while (p < e && !isspace(static_cast<unsigned char>(*p)) && *p != '(' &&
               *p != ')' && *p != ',')
            p++;
        char *word = ld::script_text_duplicate(w, p);

        if (!strcmp(word, "GROUP") || !strcmp(word, "INPUT"))
            continue;
        if (!strcmp(word, "AS_NEEDED")) {
            as_needed_depth = paren + 1;
            continue;
        }
        if (!strcmp(word, "OUTPUT_FORMAT") || !strcmp(word, "OUTPUT_ARCH") ||
            !strcmp(word, "SEARCH_DIR")) {
            /* skip the parenthesised argument */
            while (p < e && *p != '(')
                p++;
            int dpt = 0;

            for (; p < e; p++) {
                if (*p == '(')
                    dpt++;
                else if (*p == ')' && --dpt == 0) {
                    p++;
                    break;
                }
            }
            continue;
        }
        if (!paren) {
            ld::error_report(
                ctx, "%s: unsupported command in an input linker script: %s",
                path, word);
            return;
        }
        const char *file = word;

        /* (as lld: an absolute name in a script below --sysroot is below it
           too, where there is one) */
        if (word[0] == '/' && is_below_sysroot(ctx, path)) {
            size_t size = strlen(ctx->options.sysroot) + strlen(word) + 1;
            char *below = static_cast<char *>(ld::region_alloc(size));
            snprintf(below, size, "%s%s", ctx->options.sysroot, word);
            if (ld::input_is_there(ld::files_given, ctx->options.directory_fd,
                                   below))
                file = below;
        }
        if (word[0] != '/' && strncmp(word, "-l", 2) &&
            !ld::input_is_there(ld::files_given, ctx->options.directory_fd,
                                word)) {
            /* a relative name: the script's directory, then the library path (as lld) */
            const char *sl = strrchr(path, '/');
            char *c = static_cast<char *>(
                ld::region_alloc(strlen(path) + strlen(word) + 2));

            int selected = 0;
            if (sl) {
                selected = static_cast<int>(sl - path);
            } else {
                selected = 1;
            }
            const char *selected_2 = nullptr;
            if (sl) {
                selected_2 = path;
            } else {
                selected_2 = ".";
            }
            sprintf(c, "%.*s/%s", selected, selected_2, word);
            file = c;
            for (uint32_t k = 0;
                 !ld::input_is_there(ld::files_given, ctx->options.directory_fd,
                                     file) &&
                 k < ctx->options.library_directories.size();
                 k++) {
                c = static_cast<char *>(ld::region_alloc(
                    strlen(ctx->options.library_directories[k]) + strlen(word) +
                    2));
                sprintf(c, "%s/%s", ctx->options.library_directories[k], word);
                file = c;
            }
        }
        if (!strncmp(word, "-l", 2)) {
            file = ld::library_find(ctx, word + 2);
            if (!file) {
                ld::error_report(ctx, "%s: unable to find library %s", path,
                                 word);
                continue;
            }
        }
        ld::input_expand(
            ctx, outv,
            VCC_LITERAL(ld::InputArgument, .path = file, .whole = in.whole,
                        .as_needed = as_needed_depth >= 0 || in.as_needed,
                        .static_only = in.static_only),
            depth + 1);
    }
}

void input_expand(ld::Context *ctx, ld::InputVector *outv, ld::InputArgument in,
                  int depth)
{
    size_t n = 0;
    uint8_t *b = ld::file_map(ctx, in.path, &n);

    if (!b)
        return;
    if (depth > 8) {
        ld::error_report(ctx, "%s: input linker scripts nested too deeply",
                         in.path);
        return;
    }
    if (!in.binary && ld::is_input_script(b, n)) {
        ld::expand_script(ctx, outv, in, common::object_at<const char>(b), n,
                          depth);
        ld::region_unmap(b, n); /* (its words were copied) */
        return;
    }
    in.buf = b;
    in.size = n;
    outv->push_back(in);
}

} // namespace ld

} // extern "C++"
