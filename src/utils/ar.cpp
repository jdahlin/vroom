/*
 * ar inside vccd: the archiver Kbuild runs as $(AR), byte-identical to
 * llvm-ar for what Kbuild does with it, so no llvm-ar is needed:
 *
 *   ar cDPrST A FILE...        every built-in.a (thin, no symbol table)
 *   ar cDPrsT A FILE...        lib.a (thin, with a symbol table)
 *   ar cDPrS --thin A FILE...  vmlinux.a
 *   ar mPi POS A MEMBER...     move MEMBERs before POS (head objects first)
 *   ar t A                     list the members
 *
 * and the MinGW world's ar rcs/rc/qc/crsD on COFF x86-64 objects and import
 * records (libvccrt.a, src/runtime/build.sh; bench/var-cmp.py coff).
 *
 * Operations r, m, t, q, s (p, x, d: regular archives only); modifiers c D U P s S T u(ignored) i b a, and --thin.
 * A regular archive (GNU format: basenames, "name/" or "/OFFSET" into "//"
 * for names of 16 bytes or more, each such name once, the data padded to even
 * with '\n') is only created and updated (r by basename, q, d, s, m) and read
 * (t, p, x).  Its format is llvm-ar's: from the first member of a new one
 * (GNU for ELF; COFF for a COFF object or import record: GNU's layout with a
 * second linker member, see ar_archive_write; BSD for Mach-O; for anything
 * else the host's, BSD on macOS and GNU elsewhere), an existing one keeps its
 * own (one without a symbol table becomes COFF when its first member is).
 * The symbol table has ELF64's global defined symbols and COFF's external
 * ones as llvm reads them (ar_coff_symbols_read); a malformed object fails
 * the request as it fails llvm-ar.  D (the default): dates, uids and gids 0,
 * mode 644; U: the files' own, the symbol tables dated now.
 * A thin archive's members are paths, relative to the archive's directory,
 * with no data:
 *
 *   !<thin>\n
 *   "/" member:   symbol table unless S (and only if some member is an
 *                 object): big-endian count, the offset of
 *                 each symbol's member header, NUL-terminated names, padded
 *                 to even length with NUL (global defined symbols)
 *   "//" member:  "PATH/\n" per member, padded to even length with '\n'
 *   per member:   header "/OFFSET-IN-//", date/uid/gid 0 (D), mode, size
 *
 * The semantics follow llvm-ar's: new members are added in command-line
 * order (a thin archive given as a file is flattened into its members); r
 * replaces an old member of the same path in place; m moves the named
 * members, in archive order, before (i, b) or after (a) POS, where POS is
 * compared with the stored names as given.  Other paths are compared and
 * made relative lexically (".", ".." and "//" resolved against
 * the request's cwd).  The archive is written to a temporary file and
 * renamed; on an error nothing is written.
 *
 * Why: llvm-ar is a ~167 M-instruction process start on macOS (dyld binds
 * libLLVM.dylib), and Kbuild runs it once per directory (~420 times).
 */
#include <algorithm>
#include <array>
#include "common/attributes.h"
#include "common/literal.h"
#include "common/response-files.h"
#include <stdarg.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "utils/ar.h"
#include "common/archive-reader.h"
#include "common/buffer.h"
#include "port/file.h"
#include "common/scoped-cleanup.h"
#include "common/span.h"

namespace utils
{

/* ---------------- growable buffer ---------------- */

/* ---------------- request state ---------------- */

struct Member {
    char *name;          /* as stored: relative to the archive's directory */
    char *absolute_name; /* absolute, normalized */
    uint32_t mode;
    uint64_t size;
    const unsigned char *
        data; /* a regular archive's member: its bytes in the old archive (abs NULL) */
    int64_t mtime; /* U (not deterministic): the header's date, uid and gid */
    uint64_t uid, gid;
};

struct MemberList {
    utils::Member *members;
    size_t count, capacity;

    /* the count elements at members */
    auto members_range() const
    {
        return common::vspan(members, count);
    }
};

struct Request {
    const char *cwd;
    int outfd, errfd;
    char *directory; /* the archive's directory, absolute, normalized */
    bool failed;
    bool thin; /* the archive written is thin */
    bool
        real_times; /* U: each member's date, uid, gid and mode; the symbol tables' date now */
    int64_t now;
};

static VFORMAT(2, 3) void error_report(utils::Request *q, const char *fmt, ...)
{
    std::array<char, 4200> line;
    va_list ap;
    int n = 0;

    va_start(ap, fmt);
    n = vsnprintf(line.data(), sizeof(line), fmt, ap);
    va_end(ap);

    q->failed = true;
    if (q->errfd >= 0 && n > 0)
        (void)!port::file_write_bytes(q->errfd, line.data(),
                                      n < static_cast<int>(sizeof(line))
                                          ? static_cast<size_t>(n)
                                          : static_cast<int>(sizeof(line)) - 1);
}

static bool member_list_push(utils::MemberList *l, utils::Member m)
{
    if (l->count == l->capacity) {
        size_t cap = 0;
        if (l->capacity) {
            cap = l->capacity * 2;
        } else {
            cap = 256;
        }
        auto *p = static_cast<utils::Member *>(
            realloc(l->members, cap * sizeof(utils::Member)));

        if (!p)
            return false;
        l->members = p;
        l->capacity = cap;
    }
    l->members[l->count++] = m;
    return true;
}

static void ar_member_list_free(utils::MemberList *l)
{
    for (const auto &member : l->members_range()) {
        free(member.name);
        free(member.absolute_name);
    }
    free(l->members);
    l->members = nullptr;
    l->count = l->capacity = 0;
}

/* ---------------- paths ---------------- */

/* base + path, absolute and lexically normalized ("." and ".." resolved) */
static void ar_buffer_finish(common::Buffer *b)
{
    free(b->p);
    b->p = nullptr;
}

static char *path_normalize(const char *base, const char *path)
{
    size_t bl = path[0] == '/' ? 0 : strlen(base), pl = strlen(path), n = 0;
    char *in = static_cast<char *>(malloc(bl + pl + 2)),
         *out = static_cast<char *>(malloc(bl + pl + 2)), *s = nullptr;

    if (!in || !out) {
        free(in);
        free(out);
        return nullptr;
    }
    memcpy(in, base, bl);
    in[bl] = '/';
    memcpy(in + bl + 1, path, pl + 1);
    for (s = in; *s;) {
        char *e = nullptr;
        size_t l = 0;

        while (*s == '/')
            s++;
        for (e = s; *e && *e != '/'; e++)
            ;
        l = static_cast<size_t>(e - s);
        if (l == 2 && s[0] == '.' && s[1] == '.') {
            while (n > 0 && out[n - 1] != '/')
                n--;
            if (n > 0)
                n--;
        } else if (l && !(l == 1 && s[0] == '.')) {
            out[n++] = '/';
            memcpy(out + n, s, l);
            n += l;
        }
        s = e;
    }
    if (!n)
        out[n++] = '/';
    out[n] = 0;
    free(in);
    return out;
}

/* the directory part of an absolute normalized path */
static char *path_directory(const char *abs)
{
    const char *s = strrchr(abs, '/');

    size_t selected = 0;
    if (s == abs) {
        selected = 1;
    } else {
        selected = static_cast<size_t>(s - abs);
    }
    return strndup(abs, selected);
}

/* abs relative to dir (both absolute, normalized) */
static char *path_relative(const char *dir, const char *abs)
{
    size_t k = 0, last = 0, up = 0, i = 0;
    const char *rest = nullptr;
    char *r = nullptr, *p = nullptr;

    if (!strcmp(dir, "/"))
        return strdup(abs + 1);
    /* common leading components */
    for (;;) {
        if (dir[k] == 0 && (abs[k] == '/' || abs[k] == 0)) {
            last = k;
            break;
        }
        if (dir[k] != abs[k])
            break;
        if (dir[k] == '/')
            last = k;
        k++;
    }
    for (i = last; dir[i]; i++)
        if (dir[i] == '/')
            up++;
    rest = abs + last + (abs[last] == '/');
    if (!(r = static_cast<char *>(malloc(up * 3 + strlen(rest) + 1))))
        return nullptr;
    for (p = r; up--; p += 3)
        memcpy(p, "../", 3);
    strcpy(p, rest);
    return r;
}

/* ---------------- reading ---------------- */

static uint64_t field_number_parse(const unsigned char *s, size_t n, int base)
{
    std::array<char, 24> b;

    if (n >= sizeof(b))
        n = sizeof(b) - 1;
    memcpy(b.data(), s, n);
    b[n] = 0;
    return strtoull(b.data(), nullptr, base);
}

/*
 * Append the members of the thin archive at abs (vfile_mapping as d) to l: names
 * are made relative to q->directory, mode and size come from the headers.
 * shown is the path the user gave, for messages.
 */
static bool thin_archive_read(utils::Request *q, const char *abs,
                              const char *shown, const port::FileMapping *d,
                              utils::MemberList *l)
{
    common::AutoFree adir = utils::path_directory(abs);
    common::ArchiveCursor cursor;
    common::ArchiveMember member;
    bool ok = adir != nullptr;

    if (common::archive_format_detect(d->p, d->n) !=
        common::VarchiveFormatThin) {
        utils::error_report(q, "ar: error: %s: %s\n", shown,
                            "only thin archives are supported");
        return false;
    }
    common::archive_cursor_init(&cursor, d->p, d->n);
    while (ok && common::archive_member_next(&cursor, &member)) {
        if (member.kind != common::VarchiveMemberFile) {
            /* the symbol table, the names */
        } else if (member.NameKind == common::VarchiveNameLong &&
                   cursor.long_names) {
            utils::Member m = {.name = nullptr};
            common::AutoFree<char> nm = nullptr;

            if (!member.name || !member.name_length ||
                !member.name_ends_in_slash) {
                utils::error_report(q, "ar: error: %s: %s\n", shown,
                                    "malformed thin archive");
                ok = false;
                break;
            }
            nm = strndup(member.name, member.name_length);
            if (nm) {
                m.absolute_name = utils::path_normalize(adir, nm);
            } else {
                m.absolute_name = nullptr;
            }
            if (m.absolute_name) {
                m.name = utils::path_relative(q->directory, m.absolute_name);
            } else {
                m.name = nullptr;
            }
            m.mode = static_cast<uint32_t>(utils::field_number_parse(
                reinterpret_cast<const unsigned char *>(member.header) + 40, 8,
                8));
            m.mtime = static_cast<int64_t>(utils::field_number_parse(
                reinterpret_cast<const unsigned char *>(member.header) + 16, 12,
                10));
            m.uid = utils::field_number_parse(
                reinterpret_cast<const unsigned char *>(member.header) + 28, 6,
                10);
            m.gid = utils::field_number_parse(
                reinterpret_cast<const unsigned char *>(member.header) + 34, 6,
                10);
            m.size = member.stored_size;
            if (!m.name || !utils::member_list_push(l, m)) {
                free(m.name);
                free(m.absolute_name);
                ok = false;
            }
        } else {
            utils::error_report(q, "ar: error: %s: %s\n", shown,
                                "unsupported archive member");
            ok = false;
        }
        common::archive_cursor_advance(&cursor, &member);
    }
    return ok;
}

/* append the file given as path (into a thin archive, a thin archive is flattened and
   a regular one refused; a regular archive takes either as a file) */
static bool member_file_add(utils::Request *q, const char *path,
                            utils::MemberList *l)
{
    common::AutoFree abs = utils::path_normalize(q->cwd, path);
    port::FileStat st;
    port::MappedFile d;
    bool ok = false;

    if (!abs)
        return false;
    if (!port::file_map(abs, &d, &st)) {
        utils::error_report(q, "ar: error: %s: %s\n", path, strerror(errno));
        return false;
    }
    if (q->thin &&
        common::archive_format_detect(d.p, d.n) == common::VarchiveFormatThin) {
        ok = utils::thin_archive_read(q, abs, path, &d, l);
    } else if (q->thin && common::archive_format_detect(d.p, d.n) ==
                              common::VarchiveFormatRegular) {
        utils::error_report(q, "ar: error: %s: %s\n", path,
                            "a regular archive cannot go into a thin one");
        ok = false;
    } else {
        utils::Member m = {.name = utils::path_relative(q->directory, abs),
                           .absolute_name = abs,
                           .mode = (st.st_mode & 07777),
                           .size = static_cast<uint64_t>(st.st_size),
                           .data = nullptr,
                           .mtime = static_cast<int64_t>(st.st_mtim.tv_sec),
                           .uid = static_cast<uint64_t>(st.st_uid),
                           .gid = static_cast<uint64_t>(st.st_gid)};

        ok = m.name && utils::member_list_push(l, m);
        if (ok)
            abs = nullptr; /* (the member owns it now) */
        else
            free(m.name);
    }
    return ok;
}

/* ---------------- symbol table ---------------- */

static uint16_t load_u16_le(const unsigned char *p)
{
    return static_cast<uint16_t>(p[0] | p[1] << 8);
}
static uint32_t load_u32_le(const unsigned char *p)
{
    return utils::load_u16_le(p) |
           static_cast<uint32_t>(utils::load_u16_le(p + 2)) << 16;
}
static uint64_t load_u64_le(const unsigned char *p)
{
    return utils::load_u32_le(p) |
           static_cast<uint64_t>(utils::load_u32_le(p + 4)) << 32;
}

/*
 * The archive's symbols, member by member in archive order and in each
 * member's symbol-table order: names[offset, offset + length) (followed by a
 * NUL in names; a COFF short name can hold a NUL of its own).
 */
struct Symbol {
    uint32_t offset, length, member;
};

struct SymbolTable {
    common::Buffer names;
    utils::Symbol *symbols;
    size_t count, capacity;
    bool
        any_object; /* a member is an object file: the archive gets a symbol table */
    bool coff_arm64,
        coff_other; /* COFF members for ARM64, for another machine */
    bool failed;
};

static void ar_symbol_table_finish(utils::SymbolTable *t)
{
    free(t->names.p);
    free(t->symbols);
    memset(t, 0, sizeof(*t));
}

/* one symbol of member: prefix (may be "") and name[0, length) */
static void symbol_add(utils::SymbolTable *t, uint32_t member,
                       const char *prefix, const void *name, size_t length)
{
    size_t pl = strlen(prefix);

    if (t->count == t->capacity) {
        size_t cap = 0;
        if (t->capacity) {
            cap = t->capacity * 2;
        } else {
            cap = 1024;
        }
        auto *p = static_cast<utils::Symbol *>(
            realloc(t->symbols, cap * sizeof(utils::Symbol)));

        if (!p) {
            t->failed = true;
            return;
        }
        t->symbols = p;
        t->capacity = cap;
    }
    if (t->names.n + pl + length + 1 > UINT32_MAX) {
        t->failed = true;
        return;
    }
    t->symbols[t->count++] = VCC_LITERAL(utils::Symbol, (uint32_t)t->names.n,
                                         (uint32_t)(pl + length), member);
    common::buffer_append(&t->names, prefix, pl);
    common::buffer_append(&t->names, name, length);
    common::buffer_append(&t->names, "", 1);
}

/*
 * Global (or weak) defined symbols of an ELF64 little-endian object, in
 * symbol-table order, as llvm's archive writer takes them: no undefined,
 * local, section or file symbols.  Other files have no symbols, and an
 * archive without any object file gets no symbol table (any_object).
 */
static bool elf_symbols_read(const port::FileMapping *d, utils::SymbolTable *t,
                             uint32_t member)
{
    const unsigned char *p = d->p;
    uint64_t shoff = 0, shnum = 0, i = 0;
    unsigned shentsize = 0;

    if (d->n < 64 || memcmp(p, "\177ELF", 4) || p[4] != 2 || p[5] != 1)
        return true;
    t->any_object = true;
    shoff = utils::load_u64_le(p + 0x28);
    shentsize = utils::load_u16_le(p + 0x3a);
    shnum = utils::load_u16_le(p + 0x3c);
    if (shentsize < 64 || shoff > d->n)
        return true;
    if (!shnum && shoff + 64 <= d->n)
        shnum = utils::load_u64_le(p + shoff + 0x20);
    if (shnum > (d->n - shoff) / shentsize)
        return true;
    for (i = 0; i < shnum; i++) {
        const unsigned char *sh = p + shoff + i * shentsize, *str = nullptr;
        uint64_t off = 0, size = 0, ent = 0, n = 0, j = 0, soff = 0, ssize = 0;
        unsigned link = 0;

        if (utils::load_u32_le(sh + 4) != 2) /* SHT_SYMTAB */
            continue;
        off = utils::load_u64_le(sh + 0x18);
        size = utils::load_u64_le(sh + 0x20);
        link = utils::load_u32_le(sh + 0x28);
        ent = utils::load_u64_le(sh + 0x38);
        if (ent < 24 || off > d->n || size > d->n - off || link >= shnum)
            return false;
        sh = p + shoff + static_cast<uint64_t>(link) * shentsize;
        soff = utils::load_u64_le(sh + 0x18);
        ssize = utils::load_u64_le(sh + 0x20);
        if (soff > d->n || ssize > d->n - soff)
            return false;
        str = p + soff;
        n = size / ent;
        for (j = 1; j < n; j++) {
            const unsigned char *s = p + off + j * ent;
            unsigned bind = s[4] >> 4, type = s[4] & 15;
            uint32_t nm = utils::load_u32_le(s);
            size_t len = 0;

            if (bind == 0 || type == 3 || type == 4 ||
                utils::load_u16_le(s + 6) == 0)
                continue;
            if (nm >= ssize)
                return false;
            len = strnlen(reinterpret_cast<const char *>(str) + nm, ssize - nm);
            if (nm + len >= ssize)
                return false;
            utils::symbol_add(t, member, "", str + nm, len);
        }
        return true; /* one symbol table per object */
    }
    return true;
}

/*
 * COFF, as llvm's object library reads it for llvm-ar.  What a member is
 * comes from its first bytes (llvm's identify_magic): a COFF object for the
 * Windows machine types it lists, "\0\0" (machine unknown) included, a
 * bigobj ("\0\0\xff\xff" with bigobj's UUID at 12), or a short import record
 * (the same signature without it).  Files under 4 bytes are nothing.
 */
enum FileType {
    ArFileOther,
    ArFileElf,
    ArFileMacho,
    ArFileCoff,
    ArFileCoffImport,
};

static constexpr unsigned char coff_bigobj_magic[16] = {
    0xc7, 0xa1, 0xba, 0xd1, 0xee, 0xba, 0xa9, 0x4b,
    0xaf, 0x20, 0xfa, 0xf6, 0x6a, 0xa4, 0xdc, 0xb8,
};
static constexpr unsigned char coff_cl_gl_magic[16] = {
    /* cl.exe's /GL objects: not symbolic */
    0x38, 0xfe, 0xb3, 0x0c, 0xa5, 0xd9, 0xab, 0x4d,
    0xac, 0x9b, 0xd6, 0xb6, 0x22, 0x26, 0x53, 0xc2,
};
static constexpr unsigned char coff_resource_magic[16] = {
    /* a .res file */
    0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
    0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00,
};

static utils::FileType file_type_identify(const unsigned char *p, size_t n)
{
    if (n >= 4 && !memcmp(p, "\177ELF", 4))
        return utils::ArFileElf;
    if (n < 4)
        return utils::ArFileOther;
    if (!memcmp(p, "\xfe\xed\xfa\xce", 4) ||
        !memcmp(p, "\xfe\xed\xfa\xcf", 4) ||
        !memcmp(p, "\xce\xfa\xed\xfe", 4) || !memcmp(p, "\xcf\xfa\xed\xfe", 4))
        return utils::ArFileMacho;
    switch (p[0]) {
    case 0x00:
        if (p[1] == 0 && p[2] == 0xff && p[3] == 0xff) {
            if (n < 28)
                return utils::ArFileCoffImport;
            if (!memcmp(p + 12, utils::coff_bigobj_magic, 16))
                return utils::ArFileCoff;
            if (!memcmp(p + 12, utils::coff_cl_gl_magic, 16))
                return utils::ArFileOther;
            return utils::ArFileCoffImport;
        }
        if (n >= 16 && !memcmp(p, utils::coff_resource_magic, 16))
            return utils::ArFileOther;
        if (p[1] == 0) {
            return utils::ArFileCoff;
        }
        return utils::ArFileOther;

    case 0x64: /* x86-64, arm64 */
    {
        if (p[1] == 0x86 || p[1] == 0xaa) {
            return utils::ArFileCoff;
        }
        return utils::ArFileOther;
    }
    case 0x41: /* arm64ec */
    case 0x4e: /* arm64x */
    {
        if (p[1] == 0xa6) {
            return utils::ArFileCoff;
        }
        return utils::ArFileOther;
    }
    case 0xf0:
    case 0x83:
    case 0x84:
    case 0x66:
    case 0x50:
    case 0x4c:
    case 0xc4:
        if (p[1] == 0x01)
            return utils::ArFileCoff;
        [[fallthrough]];
    case 0x90:
    case 0x68: {
        if (p[1] == 0x02) {
            return utils::ArFileCoff;
        }
        return utils::ArFileOther;
    }
    }
    return utils::ArFileOther;
}

/*
 * ARM64EC and ARM64X objects, and an archive with both ARM64 and other COFF
 * members, get llvm-ar's "/<ECSYMBOLS>/" member as well (the symbols of the
 * members that are not ARM64): var does not write it and refuses them.
 */
static bool coff_machine_is_arm64ec(unsigned machine)
{
    return machine == 0xa641 || machine == 0xa64e; /* ARM64EC, ARM64X */
}

static void coff_machine_note(utils::SymbolTable *t, unsigned machine)
{
    if (machine == 0xaa64)
        t->coff_arm64 = true;
    else
        t->coff_other = true;
}

enum ReadResult {
    ArReadOk,
    ArReadMalformed, /* llvm-ar fails on it too */
    ArReadUnsupported, /* llvm-ar would write a member var does not (ARM64EC's "/<ECSYMBOLS>/") */
};

/*
 * A COFF object's archive symbols (llvm's isArchiveSymbol on COFF's symbol
 * flags): external symbols but the undefined ones (section 0 and value 0;
 * a common symbol has a size as its value and is kept), and weak externals
 * unless their auxiliary record asks for other than an alias search (an
 * auxiliary record past the end of the file reads as 0).  A header or
 * section table past the end, or a long name with no string table, is
 * malformed; a symbol or string table that does not fit, or a string table
 * whose last byte is not NUL, leaves the object without symbols (llvm
 * recovers there).  A regular header with 0xffff sections is an import
 * library to llvm, and has no symbols.
 */
static utils::ReadResult coff_symbols_read(const unsigned char *p, size_t n,
                                           utils::SymbolTable *t,
                                           uint32_t member)
{
    uint64_t sections = 0, table = 0, symbols = 0, entry = 0, section_table = 0;
    uint64_t strtab = 0, strtab_size = 0, i = 0;
    unsigned machine = 0;
    bool big = false;

    if (n >= 56 && utils::load_u16_le(p) == 0 &&
        utils::load_u16_le(p + 2) == 0xffff && utils::load_u16_le(p + 4) >= 2 &&
        !memcmp(p + 12, utils::coff_bigobj_magic, 16)) {
        big = true;
        machine = utils::load_u16_le(p + 6);
        sections = utils::load_u32_le(p + 44);
        table = utils::load_u32_le(p + 48);
        symbols = utils::load_u32_le(p + 52);
        section_table = 56;
        entry = 20;
    } else {
        if (n < 20)
            return utils::ArReadMalformed;
        machine = utils::load_u16_le(p);
        sections = utils::load_u16_le(p + 2);
        table = utils::load_u32_le(p + 8);
        symbols = utils::load_u32_le(p + 12);
        section_table = 20 + static_cast<uint64_t>(utils::load_u16_le(p + 16));
        entry = 18;
        if (sections == 0xffff) {
            t->any_object = true;
            utils::coff_machine_note(t, machine);
            return utils::ArReadOk;
        }
    }
    if (section_table + sections * 40 > n)
        return utils::ArReadMalformed;
    t->any_object = true;
    utils::coff_machine_note(t, machine);
    if (utils::coff_machine_is_arm64ec(machine))
        return utils::ArReadUnsupported;
    if (!table)
        return utils::ArReadOk;
    /* llvm: the string table where the symbols end, in 32 bits; the symbols run
	   from the table to it (one at most when it is before the table) */
    strtab =
        static_cast<uint32_t>(table + static_cast<uint32_t>(symbols * entry));
    if (strtab + 4 > n)
        return utils::ArReadOk;
    strtab_size = utils::load_u32_le(p + strtab);
    if (strtab + strtab_size > n)
        return utils::ArReadOk;
    strtab_size = std::max<uint64_t>(strtab_size, 4);
    if (strtab_size > 4 && p[strtab + strtab_size - 1] != 0)
        return utils::ArReadOk;
    for (i = table; i != strtab && i + entry <= n;) {
        const unsigned char *s = p + i;
        unsigned storage = s[entry - 2], aux = s[entry - 1];
        uint64_t next = i + entry * (1 + static_cast<uint64_t>(aux));

        if (next < strtab) {
            i = next;
        } else {
            i = strtab;
        }
        int64_t section = 0;
        if (big) {
            section = static_cast<int32_t>(utils::load_u32_le(s + 12));
        } else {
            section = static_cast<int16_t>(utils::load_u16_le(s + 12));
        }
        uint32_t value = utils::load_u32_le(s + 8);
        bool keep = false;

        if (storage == 2) /* IMAGE_SYM_CLASS_EXTERNAL */
            keep = section != 0 || value != 0;
        else if (storage == 105) { /* IMAGE_SYM_CLASS_WEAK_EXTERNAL */
            keep = true;
            if (aux) {
                uint64_t a = static_cast<uint64_t>(s - p) +
                             entry; /* TagIndex, Characteristics */

                keep = a + 8 <= n && utils::load_u32_le(p + a + 4) ==
                                         3; /* IMAGE_WEAK_EXTERN_SEARCH_ALIAS */
            }
        }
        if (!keep)
            continue;
        if (!utils::load_u32_le(s)) {
            uint32_t offset = utils::load_u32_le(s + 4);

            if (strtab_size <= 4 || offset >= strtab_size)
                return utils::ArReadMalformed;
            utils::symbol_add(
                t, member, "", p + strtab + offset,
                strnlen(reinterpret_cast<const char *>(p) + strtab + offset,
                        strtab_size - offset));
        } else {
            size_t length = 0;
            if (s[7]) {
                length = 8;
            } else {
                length = strlen(reinterpret_cast<const char *>(s));
            }
            utils::symbol_add(t, member, "", s, length);
        }
    }
    return utils::ArReadOk;
}

/*
 * A short import record (llvm's COFFImportFile): "__imp_NAME", then NAME
 * unless the import is data (type 1).  NAME runs from byte 20 to a NUL or
 * the end of the member (llvm's buffer ends in a NUL); a record shorter than
 * its header has the empty name.
 */
static utils::ReadResult coff_import_symbols_read(const unsigned char *p,
                                                  size_t n,
                                                  utils::SymbolTable *t,
                                                  uint32_t member)
{
    const unsigned char *name = nullptr;
    if (n > 20) {
        name = p + 20;
    } else {
        name = reinterpret_cast<const unsigned char *>("");
    }
    size_t length = 0;
    if (n > 20) {
        length = strnlen(reinterpret_cast<const char *>(name), n - 20);
    } else {
        length = 0;
    }

    t->any_object = true;
    utils::coff_machine_note(t, n >= 8 ? utils::load_u16_le(p + 6) : 0);
    if (n >= 8 && utils::coff_machine_is_arm64ec(utils::load_u16_le(p + 6)))
        return utils::ArReadUnsupported;
    utils::symbol_add(t, member, "__imp_", name, length);
    if (n < 20 || (utils::load_u16_le(p + 18) & 3) != 1)
        utils::symbol_add(t, member, "", name, length);
    return utils::ArReadOk;
}

/* ---------------- writing ---------------- */

/* a member's bytes: the old archive's, or the file mapped */
static bool member_map(const utils::Member *m, port::FileMapping *d)
{
    port::FileStat st;

    if (m->data) {
        d->p = m->data;
        d->n = m->size;
        return true;
    }
    return port::file_map(m->absolute_name, d, &st);
}

static void member_unmap(const utils::Member *m, port::FileMapping *d)
{
    if (!m->data)
        port::file_unmap(d);
}

/*
 * The symbols of every member of l, in order (see ar_symbol_table).  A
 * malformed object fails the request, as llvm-ar's writer does.
 */
static bool symbols_collect(utils::Request *q, const utils::MemberList *l,
                            utils::SymbolTable *t)
{
    for (size_t i = 0; i < l->count; i++) {
        port::FileMapping d;
        utils::ReadResult r = utils::ArReadOk;
        const char *why = "malformed ELF symbol table";

        if (!utils::member_map(&l->members[i], &d)) {
            utils::error_report(q, "ar: error: %s: %s\n", l->members[i].name,
                                strerror(errno));
            return false;
        }
        switch (utils::file_type_identify(d.p, d.n)) {
        case utils::ArFileElf:
            if (!utils::elf_symbols_read(&d, t, static_cast<uint32_t>(i)))
                r = utils::ArReadMalformed;
            break;
        case utils::ArFileCoff:
            r = utils::coff_symbols_read(d.p, d.n, t, static_cast<uint32_t>(i));
            why = "malformed COFF object";
            break;
        case utils::ArFileCoffImport:
            r = utils::coff_import_symbols_read(d.p, d.n, t,
                                                static_cast<uint32_t>(i));
            break;
        default:
            break;
        }
        utils::member_unmap(&l->members[i], &d);
        if (r == utils::ArReadUnsupported)
            why = "ARM64EC and ARM64X objects are not supported";
        if (r != utils::ArReadOk) {
            utils::error_report(q, "ar: error: %s: %s\n", l->members[i].name,
                                why);
            return false;
        }
    }
    if (t->coff_arm64 && t->coff_other) {
        utils::error_report(
            q, "ar: error: %s%s\n",
            "ARM64 and other COFF members in one archive (ARM64X) "
            "are not supported",
            "");
        return false;
    }
    if (t->failed || t->names.failed) {
        utils::error_report(q, "ar: error: %s%s\n", "out of memory", "");
        return false;
    }
    return true;
}

/* llvm's order of names (std::string's: bytes as unsigned, then length) */
static int symbol_compare(const utils::SymbolTable *t, uint32_t a, uint32_t b)
{
    const utils::Symbol *x = &t->symbols[a], *y = &t->symbols[b];
    uint32_t n = 0;
    if (x->length < y->length) {
        n = x->length;
    } else {
        n = y->length;
    }
    int c = memcmp(t->names.p + x->offset, t->names.p + y->offset, n);

    if (c) {
        return c;
    }
    return (x->length > y->length) - (x->length < y->length);
}

/* sort v[0, n) by name (merge sort; tmp has room for n) */
static void symbols_sort(const utils::SymbolTable *t, uint32_t *v,
                         uint32_t *tmp, size_t n)
{
    size_t h = n / 2, i = 0, j = h, k = 0;

    if (n < 2)
        return;
    utils::symbols_sort(t, v, tmp, h);
    utils::symbols_sort(t, v + h, tmp, n - h);
    while (i < h && j < n) {
        if (utils::symbol_compare(t, v[j], v[i]) < 0) {
            tmp[k++] = v[j++];
        } else {
            tmp[k++] = v[i++];
        }
    }
    while (i < h)
        tmp[k++] = v[i++];
    memcpy(v, tmp, k * sizeof(*v));
}

/*
 * COFF's first linker member names each symbol once: the symbols of t whose
 * name an earlier symbol does not have (llvm's map from name to member keeps
 * the first).  keep[i] for each; returns how many, or -1 out of memory.
 */
static long symbols_first_occurrences(const utils::SymbolTable *t, bool *keep)
{
    size_t cap = 16, kept = 0;
    uint32_t *slot = nullptr;

    while (cap < 2 * t->count)
        cap *= 2;
    if (!(slot = static_cast<uint32_t *>(malloc(cap * sizeof(*slot)))))
        return -1;
    memset(slot, 0xff, cap * sizeof(*slot));
    for (size_t i = 0; i < t->count; i++) {
        const unsigned char *s =
            reinterpret_cast<const unsigned char *>(t->names.p) +
            t->symbols[i].offset;
        uint64_t h = 1469598103934665603ull;
        size_t k = 0;

        for (uint32_t j = 0; j < t->symbols[i].length; j++)
            h = (h ^ s[j]) * 1099511628211ull;
        for (k = h & (cap - 1); slot[k] != UINT32_MAX; k = (k + 1) & (cap - 1))
            if (!utils::symbol_compare(t, slot[k], static_cast<uint32_t>(i)))
                break;
        keep[i] = slot[k] == UINT32_MAX;
        if (keep[i]) {
            slot[k] = static_cast<uint32_t>(i);
            kept++;
        }
    }
    free(slot);
    return static_cast<long>(kept);
}

/*
 * A member header.  Deterministic (llvm-ar's default, D): date, uid and gid
 * 0, mode 644 (the symbol tables' "0").  U: the member's own, uid and gid
 * modulo 10^6 as llvm-ar prints them, and the symbol tables dated now.
 */
static void header_append(common::Buffer *b, const char *name, const char *date,
                          const char *uid, const char *gid, const char *mode,
                          uint64_t size)
{
    char h[61];

    snprintf(h, sizeof(h), "%-16s%-12s%-6s%-6s%-8s%-10llu`\n", name, date, uid,
             gid, mode, static_cast<unsigned long long>(size));
    common::buffer_append(b, h, 60);
}

static void member_header_append(const utils::Request *q, common::Buffer *b,
                                 const char *name, const utils::Member *m,
                                 uint64_t size)
{
    char date[24], uid[24], gid[24], mode[24];

    if (!q->real_times) {
        utils::header_append(b, name, "0", "0", "0", "644", size);
        return;
    }
    snprintf(date, sizeof(date), "%lld", static_cast<long long>(m->mtime));
    snprintf(uid, sizeof(uid), "%llu",
             static_cast<unsigned long long>(m->uid % 1000000));
    snprintf(gid, sizeof(gid), "%llu",
             static_cast<unsigned long long>(m->gid % 1000000));
    snprintf(mode, sizeof(mode), "%o", static_cast<unsigned>(m->mode & 07777));
    utils::header_append(b, name, date, uid, gid, mode, size);
}

static void symbol_table_header_append(const utils::Request *q,
                                       common::Buffer *b, const char *name,
                                       uint64_t size)
{
    char date[24] = "0";

    if (q->real_times)
        snprintf(date, sizeof(date), "%lld", static_cast<long long>(q->now));
    utils::header_append(b, name, date, "0", "0", "0", size);
}

static void buffer_append_u32_be(common::Buffer *b, uint32_t v)
{
    std::array<unsigned char, 4> c = {static_cast<unsigned char>(v >> 24),
                                      static_cast<unsigned char>(v >> 16),
                                      static_cast<unsigned char>(v >> 8),
                                      static_cast<unsigned char>(v)};

    common::buffer_append(b, c.data(), 4);
}

static const char *path_base(const char *p)
{
    const char *s = strrchr(p, '/');

    if (s) {
        return s + 1;
    }
    return p;
}

static void buffer_append_u32_le(common::Buffer *b, uint32_t v)
{
    std::array<unsigned char, 4> c = {static_cast<unsigned char>(v),
                                      static_cast<unsigned char>(v >> 8),
                                      static_cast<unsigned char>(v >> 16),
                                      static_cast<unsigned char>(v >> 24)};

    common::buffer_append(b, c.data(), 4);
}

static constexpr char zero_padding[8] = {0};

/*
 * llvm-ar's Darwin (BSD) format, what it writes on macOS when an archive's
 * first member is not an object (or is Mach-O): each member "#1/N" with its
 * name (NUL-padded) at
 * the start of the data, N such that the data starts 8-aligned, the member
 * padded with '\n' to end 8-aligned; "__.SYMDEF" (unless S): the byte size
 * of the (name offset, member offset) pairs, the pairs, the string table's
 * size and the strings, zero-padded; all little-endian.
 */
static bool bsd_symbol_table_build(utils::Request *q, common::Buffer *out,
                                   const utils::MemberList *l, bool symtab)
{
    utils::SymbolTable syms = {.names = VBUFFER_STICKY_INIT};
    common::ScopeExit syms_finish{[&] { ar_symbol_table_finish(&syms); }};
    common::AutoFree mpos =
        static_cast<uint64_t *>(calloc(l->count + 1, sizeof(uint64_t)));
    uint64_t pos = 0, symsize = 0, total = 0;
    port::FileMapping d;

    if (!mpos)
        return false;
    if (symtab && !utils::symbols_collect(q, l, &syms))
        return false;
    total = syms.count;
    /* "__.SYMDEF_64" (8-byte fields) once a member starts at or past the threshold, as the GNU table */
    const char *thr_s = getenv("SYM64_THRESHOLD");
    uint64_t thr = thr_s ? strtoull(thr_s, nullptr, 0)
                         : static_cast<uint64_t>(1) << 32,
             w = 4;

    for (int pass = 0; pass < 2; pass++) {
        if (symtab) {
            symsize = 12 + w + 2 * w * total + w + syms.names.n;
            symsize += (8 - (8 + 60 + symsize) % 8) % 8;
        }
        pos = 8 + (symtab ? 60 + symsize : 0);
        for (size_t i = 0; i < l->count; i++) {
            size_t nl = strlen(utils::path_base(l->members[i].name)),
                   npad = (8 - (pos + 60 + nl) % 8) % 8;
            uint64_t body = nl + npad + l->members[i].size;

            mpos[i] = pos;
            pos += 60 + body + (8 - (pos + 60 + body) % 8) % 8;
        }
        if (w == 8 || !symtab || !l->count || mpos[l->count - 1] < thr)
            break;
        w = 8;
    }
    common::buffer_append(out, "!<arch>\n", 8);
    if (symtab) {
        uint64_t start = out->n;

        utils::symbol_table_header_append(q, out, "#1/12", symsize);
        const char *selected = nullptr;
        if (w == 8) {
            selected = "__.SYMDEF_64";
        } else {
            selected = "__.SYMDEF\0\0\0";
        }
        common::buffer_append(out, selected, 12);
#define LEW(v)                                                                 \
    do {                                                                       \
        utils::buffer_append_u32_le(out, (uint32_t)(v));                       \
        if (w == 8)                                                            \
            utils::buffer_append_u32_le(out, (uint32_t)((uint64_t)(v) >> 32)); \
    } while (0)
        LEW(2 * w * total);
        for (size_t k = 0; k < syms.count; k++) {
            LEW(syms.symbols[k].offset);
            LEW(mpos[syms.symbols[k].member]);
        }
        LEW(syms.names.n);
#undef LEW
        common::buffer_append(out, syms.names.p, syms.names.n);
        common::buffer_append(out, utils::zero_padding,
                              60 + symsize - (out->n - start));
    }
    for (size_t i = 0; i < l->count; i++) {
        const char *bn = utils::path_base(l->members[i].name);
        size_t nl = strlen(bn), npad = (8 - (mpos[i] + 60 + nl) % 8) % 8;
        uint64_t body = nl + npad + l->members[i].size,
                 tail = (8 - (mpos[i] + 60 + body) % 8) % 8;
        std::array<char, 32> nm;

        snprintf(nm.data(), sizeof nm, "#1/%zu", nl + npad);
        utils::member_header_append(q, out, nm.data(), &l->members[i],
                                    body + tail);
        common::buffer_append(out, bn, nl);
        common::buffer_append(out, utils::zero_padding, npad);
        if (!utils::member_map(&l->members[i], &d)) {
            utils::error_report(q, "ar: error: %s: %s\n", l->members[i].name,
                                strerror(errno));
            return false;
        }
        unsigned long selected_2 = 0;
        if (l->members[i].size < d.n) {
            selected_2 = l->members[i].size;
        } else {
            selected_2 = d.n;
        }
        common::buffer_append(out, d.p, selected_2);
        utils::member_unmap(&l->members[i], &d);
        common::buffer_append(out, "\n\n\n\n\n\n\n\n", tail);
    }
    return !out->failed;
}

static void ar_request_finish(utils::Request *q)
{
    free(q->directory);
    q->directory = nullptr;
}

/*
 * The archive formats llvm-ar writes: GNU (ELF members, and on Linux
 * anything that is not an object), COFF (the first member a COFF object or
 * import record: GNU's layout with two symbol tables) and BSD (Darwin's, for
 * Mach-O and on macOS for anything that is not an object).
 *
 * COFF's first linker member is GNU's table with each name once; the second
 * (all little-endian): the member count, each member's header offset, the
 * symbol count, per symbol in name order its member's 1-based index (16
 * bits), the names in that order; both padded to even with NUL.  When the
 * symbol table would need 64-bit offsets, llvm-ar falls back to GNU's
 * "/SYM64/" (every symbol, one table).
 */
enum Kind {
    ArKindGnu,
    ArKindCoff,
    ArKindBsd,
};

/* llvm-ar's format for an archive whose first member is p[0, n) (its getKindFromMember) */
static utils::Kind kind_of_member(const unsigned char *p, size_t n)
{
    switch (utils::file_type_identify(p, n)) {
    case utils::ArFileElf:
        return utils::ArKindGnu;
    case utils::ArFileCoff:
        return utils::ArKindCoff;
    case utils::ArFileCoffImport:
        if (n >=
            20) /* a record shorter than its header is no COFF to llvm-ar here */
            return utils::ArKindCoff;
        break;
    case utils::ArFileMacho:
        return utils::ArKindBsd;
    default:
        break;
    }
#ifdef __APPLE__
    return ArKindBsd; /* the host's: Darwin */
#else
    return utils::ArKindGnu;
#endif
}

/*
 * "//" into names (emptied first): a thin archive's paths, "PATH/\n" each; a
 * regular one's names of 16 bytes or more, each name once (members of the
 * same name share it, as llvm-ar's), "NAME/\n", in a COFF archive with
 * symbol tables "NAME\0"; padded to even with '\n'.  offset[i]: member i's.
 */
static bool long_names_build(const utils::MemberList *l, bool thin, bool coff,
                             common::Buffer *names, uint64_t *offset)
{
    size_t slots = 16;
    common::AutoFree<size_t> slot = nullptr;

    names->n = 0;
    while (slots < 2 * l->count)
        slots *= 2;
    if (!(slot = static_cast<size_t *>(malloc(slots * sizeof(*slot)))))
        return false;
    memset(slot, 0xff, slots * sizeof(*slot));
    for (size_t i = 0; i < l->count; i++) {
        const char *nm = nullptr;
        if (thin) {
            nm = l->members[i].name;
        } else {
            nm = utils::path_base(l->members[i].name);
        }

        if (!thin && strlen(nm) < 16)
            continue; /* regular: "name/" in the header */
        if (!thin) {
            uint64_t h = 1469598103934665603ull;
            size_t k = 0;

            for (const auto *c = reinterpret_cast<const unsigned char *>(nm);
                 *c; c++)
                h = (h ^ *c) * 1099511628211ull;
            for (k = h & (slots - 1); slot[k] != SIZE_MAX;
                 k = (k + 1) & (slots - 1))
                if (!strcmp(utils::path_base(l->members[slot[k]].name), nm))
                    break;
            if (slot[k] != SIZE_MAX) {
                offset[i] = offset[slot[k]];
                continue;
            }
            slot[k] = i;
        }
        offset[i] = names->n;
        common::buffer_string_append(names, nm);
        if (coff && !thin)
            common::buffer_append(names, "", 1);
        else
            common::buffer_append(names, "/\n", 2);
    }
    if (names->n & 1)
        common::buffer_append(names, "\n", 1);
    return !names->failed;
}

static bool archive_write(utils::Request *q, const char *archive_abs,
                          const char *shown, const utils::MemberList *l,
                          bool symtab, bool thin, utils::Kind kind)
{
    common::Buffer out = VBUFFER_STICKY_INIT, names = VBUFFER_STICKY_INIT;
    common::ScopeExit out_finish{[&] { ar_buffer_finish(&out); }};
    common::ScopeExit names_finish{[&] { ar_buffer_finish(&names); }};
    utils::SymbolTable syms = {.names = VBUFFER_STICKY_INIT};
    common::ScopeExit syms_finish{[&] { ar_symbol_table_finish(&syms); }};
    common::AutoFree<bool> keep = nullptr;
    common::AutoFree<uint32_t> sorted = nullptr;
    common::AutoFree<uint64_t> name_offset = nullptr;
    common::AutoFree<char> tmp = nullptr;
    uint64_t total = 0, total_bytes = 0, unique = 0, unique_bytes = 0;
    uint64_t pos = 0, symsize = 0, symsize2 = 0;
    size_t i = 0;
    int fd = 0;
    bool ok = false;
    const char *selected = nullptr;

    if (kind == utils::ArKindBsd) {
        if (!utils::bsd_symbol_table_build(q, &out, l, symtab))
            return false;
        goto write;
    }
    if (!(name_offset = static_cast<uint64_t *>(
              calloc(l->count + 1, sizeof(*name_offset))))) {
        utils::error_report(q, "ar: error: %s%s\n", "out of memory", "");
        return false;
    }
    if (symtab && l->count) {
        if (!utils::symbols_collect(q, l, &syms))
            return false;
        total = syms.count;
        total_bytes = syms.names.n;
    }
    /* llvm-ar: a symbol table when a member is an object, and in a COFF
	   archive always (with no member left, two empty linker members) */
    if (l->count > 0xfffe)
        kind = utils::
            ArKindGnu; /* llvm-ar: the second linker member's 16-bit indices */
    symtab = symtab && (syms.any_object || kind == utils::ArKindCoff);
    if (!symtab || kind != utils::ArKindCoff) {
        kind = utils::ArKindGnu;
    } else {
        long kept = 0;

        if (!(keep = static_cast<bool *>(calloc(total + 1, sizeof(*keep)))) ||
            !(sorted = static_cast<uint32_t *>(
                  calloc(2 * total + 1, sizeof(*sorted)))) ||
            (kept = utils::symbols_first_occurrences(&syms, keep)) < 0) {
            utils::error_report(q, "ar: error: %s%s\n", "out of memory", "");
            return false;
        }
        for (i = 0; i < total; i++)
            if (keep[i]) {
                sorted[unique++] = static_cast<uint32_t>(i);
                unique_bytes += syms.symbols[i].length + 1;
            }
        if (unique != static_cast<uint64_t>(kept))
            return false;
        utils::symbols_sort(&syms, sorted, sorted + unique, unique);
    }
    {
        if (thin) {
            selected = "!<thin>\n";
        } else {
            selected = "!<arch>\n";
        }
        common::buffer_append(&out, selected, 8);
        if (l->count || symtab) {
            common::AutoFree mpos =
                static_cast<uint64_t *>(calloc(l->count + 1, sizeof(uint64_t)));

            if (!mpos)
                return false;
            /* llvm-ar: "/SYM64/" (8-byte count and offsets) once a member starts at or past the
		   threshold, 4 GB (SYM64_THRESHOLD in the server's environment, as llvm-ar's, for tests);
		   a COFF archive then becomes GNU's (one table, every symbol, GNU's long names) */
            const char *thr_s = getenv("SYM64_THRESHOLD");
            uint64_t thr = 0;
            if (thr_s) {
                thr = strtoull(thr_s, nullptr, 0);
            } else {
                thr = static_cast<uint64_t>(1) << 32;
            }
            bool sym64 = false;

            for (int pass = 0; pass < 2; pass++) {
                uint64_t w = 0;
                if (sym64) {
                    w = 8;
                } else {
                    w = 4;
                }

                if (!utils::long_names_build(l, thin, kind == utils::ArKindCoff,
                                             &names, name_offset)) {
                    utils::error_report(q, "ar: error: %s%s\n", "out of memory",
                                        "");
                    return false;
                }
                if (symtab && kind == utils::ArKindCoff) {
                    symsize = 4 + 4 * unique + unique_bytes;
                    symsize += symsize & 1;
                    symsize2 = 4 + 4 * static_cast<uint64_t>(l->count) + 4 +
                               2 * unique + unique_bytes;
                    symsize2 += symsize2 & 1;
                } else if (symtab) {
                    /* llvm-ar: no names at all get three NULs (older Solaris tools want a table) */
                    symsize = w + w * total + (total_bytes ? total_bytes : 3);
                    symsize += symsize & 1;
                }
                pos =
                    8 + (symtab ? 60 + symsize : 0) +
                    (symtab && kind == utils::ArKindCoff ? 60 + symsize2 : 0) +
                    (names.n || thin ? 60 + names.n : 0);
                for (i = 0; i < l->count; i++) {
                    mpos[i] = pos;
                    pos += 60 + (thin ? 0
                                      : l->members[i].size +
                                            (l->members[i].size & 1));
                }
                if (sym64 || !symtab || !l->count || mpos[l->count - 1] < thr)
                    break;
                sym64 = true;
                kind = utils::ArKindGnu;
            }
            if (symtab) {
                uint64_t start = out.n;
                bool coff = kind == utils::ArKindCoff;

                const char *name_2 = nullptr;
                if (sym64) {
                    name_2 = "/SYM64/";
                } else {
                    name_2 = "/";
                }
                utils::symbol_table_header_append(q, &out, name_2, symsize);
                if (sym64)
                    utils::buffer_append_u32_be(&out, 0);
                uint32_t selected_2 = 0;
                if (coff) {
                    selected_2 = static_cast<uint32_t>(unique);
                } else {
                    selected_2 = static_cast<uint32_t>(total);
                }
                utils::buffer_append_u32_be(&out, selected_2);
                for (size_t k = 0; k < syms.count; k++) {
                    if (coff && !keep[k])
                        continue;
                    if (sym64)
                        utils::buffer_append_u32_be(
                            &out, static_cast<uint32_t>(
                                      mpos[syms.symbols[k].member] >> 32));
                    utils::buffer_append_u32_be(
                        &out,
                        static_cast<uint32_t>(mpos[syms.symbols[k].member]));
                }
                for (size_t k = 0; k < syms.count; k++)
                    if (!coff || keep[k])
                        common::buffer_append(
                            &out, syms.names.p + syms.symbols[k].offset,
                            syms.symbols[k].length + 1);
                common::buffer_append(&out, utils::zero_padding,
                                      60 + symsize - (out.n - start));
                if (coff) {
                    start = out.n;
                    utils::symbol_table_header_append(q, &out, "/", symsize2);
                    utils::buffer_append_u32_le(
                        &out, static_cast<uint32_t>(l->count));
                    for (i = 0; i < l->count; i++)
                        utils::buffer_append_u32_le(
                            &out, static_cast<uint32_t>(mpos[i]));
                    utils::buffer_append_u32_le(&out,
                                                static_cast<uint32_t>(unique));
                    for (auto entry : common::vspan(sorted.get(), unique)) {
                        uint32_t m = syms.symbols[entry].member + 1;
                        std::array<unsigned char, 2> c = {
                            static_cast<unsigned char>(m),
                            static_cast<unsigned char>(m >> 8)};

                        common::buffer_append(&out, c.data(), 2);
                    }
                    for (auto entry : common::vspan(sorted.get(), unique))
                        common::buffer_append(
                            &out, syms.names.p + syms.symbols[entry].offset,
                            syms.symbols[entry].length + 1);
                    common::buffer_append(&out, utils::zero_padding,
                                          60 + symsize2 - (out.n - start));
                }
            }
            if (names.n || thin) {
                utils::header_append(&out, "//", "", "", "", "", names.n);
                common::buffer_append(&out, names.p, names.n);
            }
            for (i = 0; i < l->count; i++) {
                const char *bn = nullptr;
                if (thin) {
                    bn = l->members[i].name;
                } else {
                    bn = utils::path_base(l->members[i].name);
                }
                std::array<char, 24> nm;

                if (thin || strlen(bn) >= 16) {
                    snprintf(nm.data(), sizeof(nm), "/%llu",
                             static_cast<unsigned long long>(name_offset[i]));
                } else {
                    snprintf(nm.data(), sizeof(nm), "%s/", bn);
                }
                utils::member_header_append(q, &out, nm.data(), &l->members[i],
                                            l->members[i].size);
                if (!thin) {
                    port::FileMapping d;

                    if (!utils::member_map(&l->members[i], &d)) {
                        utils::error_report(q, "ar: error: %s: %s\n",
                                            l->members[i].name,
                                            strerror(errno));
                        return false;
                    }
                    unsigned long selected_3 = 0;
                    if (l->members[i].size < d.n) {
                        selected_3 = l->members[i].size;
                    } else {
                        selected_3 = d.n;
                    }
                    common::buffer_append(&out, d.p, selected_3);
                    utils::member_unmap(&l->members[i], &d);
                    if (l->members[i].size & 1)
                        common::buffer_append(&out, "\n", 1);
                }
            }
        }
    write:
        if (out.failed || names.failed || syms.failed) {
            utils::error_report(q, "ar: error: %s%s\n", "out of memory", "");
            return false;
        }

        if (!(tmp = static_cast<char *>(malloc(strlen(archive_abs) + 20))))
            return false;
        sprintf(tmp, "%s.tmp-ar-XXXXXX", archive_abs);
        if ((fd = mkstemp(tmp)) < 0) {
            utils::error_report(q, "ar: error: %s: %s\n", shown,
                                strerror(errno));
            return false;
        }
        fchmod(fd, 0644);
        {
            const char *p = out.p;
            size_t n = out.n;

            ok = true;
            while (n && ok) {
                ptrdiff_t w = port::file_write_bytes(fd, p, n);

                if (w < 0 && errno == EINTR)
                    continue;
                ok = w > 0;
                if (w > 0) {
                    p += w;
                } else {
                    p += 0;
                }
                if (w > 0) {
                    n -= static_cast<size_t>(w);
                } else {
                    n -= 0;
                }
            }
        }
        if (port::file_close(fd))
            ok = false;
        if (!ok || rename(tmp, archive_abs)) {
            utils::error_report(q, "ar: error: %s: %s\n", shown,
                                strerror(errno));
            port::path_remove(tmp);
            ok = false;
        }
        return ok;
    }
}

/* ---------------- reading a regular archive: t, p, x ---------------- */

static bool fd_write_all(int fd, const void *p, size_t n)
{
    while (n) {
        ptrdiff_t w = port::file_write_bytes(fd, p, n);

        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return false;
        p = static_cast<const char *>(p) + w;
        n -= static_cast<size_t>(w);
    }
    return true;
}

/* what a regular archive's first members say about its format (llvm's Archive) */
struct OldFormat {
    bool bsd;          /* "#1/" names */
    bool symbol_table; /* the first member is a symbol table */
    bool coff;         /* the first two are "/": COFF's two linker members */
};

/* the members of the regular archive d, in order: names as stored, data in d,
   date, uid, gid and mode from their headers */
static bool regular_archive_read(utils::Request *q, const port::FileMapping *d,
                                 const char *shown, utils::MemberList *l,
                                 utils::OldFormat *format)
{
    common::ArchiveCursor cursor;
    common::ArchiveMember member;
    unsigned index = 0;
    bool first_linker_member = false;

    common::archive_cursor_init(&cursor, d->p, d->n);
    for (; common::archive_member_next(&cursor, &member);
         common::archive_cursor_advance(&cursor, &member), index++) {
        const auto *h = reinterpret_cast<const unsigned char *>(member.header);
        bool linker_member = member.kind == common::VarchiveMemberSymbolTable &&
                             h[0] == '/' && h[1] == ' ';
        char name[4096];

        if (!member.header_valid || !member.data_fits)
            goto bad;
        if (cursor.bsd)
            format->bsd = true;
        if (index == 0) {
            format->symbol_table =
                member.kind == common::VarchiveMemberSymbolTable;
            first_linker_member = linker_member;
        } else if (index == 1 && first_linker_member && linker_member) {
            format->coff = true;
        }
        if (member.kind != common::VarchiveMemberFile)
            continue;
        if (!member.name)
            goto bad;
        snprintf(name, sizeof name, "%.*s",
                 static_cast<int>(member.name_length), member.name);
        utils::Member m = {.name = strdup(name),
                           .absolute_name = nullptr,
                           .mode = static_cast<uint32_t>(
                               utils::field_number_parse(h + 40, 8, 8)),
                           .size = member.size,
                           .data = member.data,
                           .mtime = static_cast<int64_t>(
                               utils::field_number_parse(h + 16, 12, 10)),
                           .uid = utils::field_number_parse(h + 28, 6, 10),
                           .gid = utils::field_number_parse(h + 34, 6, 10)};

        if (!m.name || !utils::member_list_push(l, m)) {
            free(m.name);
            utils::error_report(q, "ar: error: %s%s\n", "out of memory", "");
            return false;
        }
    }
    if (cursor.offset < d->n) /* fewer than a header's bytes left */
        goto bad;
    return true;
bad:
    utils::error_report(q, "ar: error: %s: %s\n", shown,
                        "truncated or malformed archive");
    return false;
}

/* t lists the names, p writes the data, x extracts into cwd (mode 644, as llvm-ar's D);
   named members only when given, each one that is not found an error */
static int regular_archive_operate(utils::Request *q,
                                   const port::FileMapping *d,
                                   const char *shown, char op, char **files,
                                   int nfiles)
{
    utils::MemberList l = {.members = nullptr};
    common::ScopeExit l_free{[&] { ar_member_list_free(&l); }};
    common::AutoFree found =
        static_cast<bool *>(calloc(static_cast<size_t>(nfiles) + 1, 1));
    common::Buffer out = VBUFFER_STICKY_INIT;
    common::ScopeExit out_finish{[&] { ar_buffer_finish(&out); }};
    int rc = 0;

    utils::OldFormat format = {.bsd = false};

    if (!found || !utils::regular_archive_read(q, d, shown, &l, &format))
        return 1;
    for (const auto &member : l.members_range()) {
        const char *name = member.name;
        bool want = !nfiles;

        for (int i = 0; i < nfiles; i++)
            if (!found[i] && !strcmp(files[i], name)) {
                found[i] = want = true;
                break;
            }
        if (!want)
            continue;
        if (op == 't') {
            common::buffer_string_append(&out, name);
            common::buffer_append(&out, "\n", 1);
        } else if (op == 'p') {
            common::buffer_append(&out, member.data, member.size);
        } else if (strchr(name, '/') || !strcmp(name, "..") ||
                   !strcmp(name, ".")) {
            utils::error_report(q, "ar: error: %s: %s\n", name,
                                "unsafe member name");
            rc = 1;
        } else {
            std::array<char, 8192> path;

            snprintf(path.data(), sizeof path, "%s/%s", q->cwd, name);
            port::File fd = port::file_create(path.data(), 0644);

            if (fd < 0 || !utils::fd_write_all(fd, member.data, member.size)) {
                utils::error_report(q, "ar: error: %s: %s\n", name,
                                    strerror(errno));
                rc = 1;
            }
        }
    }
    if (out.n && !utils::fd_write_all(q->outfd, out.p, out.n))
        rc = 1;
    for (int i = 0; i < nfiles; i++)
        if (!found[i]) {
            utils::error_report(q, "ar: error: '%s'%s was not found\n",
                                files[i], "");
            rc = 1;
        }
    return rc || out.failed;
}

/* ---------------- operations ---------------- */

static void ar_response_free(common::ResponseMemory ***keep)
{
    common::response_files_free(**keep);
}

int run(const char *cwd, int argc, char **argv, int outfd, int errfd)
{
    utils::Request q = {.cwd = cwd, .outfd = outfd, .errfd = errfd};
    common::ScopeExit q_finish{[&] { ar_request_finish(&q); }};
    const char *ops = nullptr, *relpos = nullptr, *archive = nullptr;
    bool thin = false, symtab = true, create = false, before = false,
         after = false, fullpath = false, sflag = false;
    char op = 0;
    common::AutoFree<char> archive_abs = nullptr;
    common::AutoFree<char *> files = nullptr;
    int nfiles = 0, i = 0, rc = 1;
    utils::MemberList old = {.members = nullptr}, res = {.members = nullptr},
                      moved = {.members = nullptr};
    common::ScopeExit old_free{[&] { ar_member_list_free(&old); }};
    common::ScopeExit res_free{[&] { ar_member_list_free(&res); }};
    common::ScopeExit moved_free{[&] { ar_member_list_free(&moved); }};
    port::FileStat st;
    port::MappedFile d;
    bool have_old = false, regular_old = false;
    utils::OldFormat format = {.bsd = false};
    utils::Kind kind = utils::ArKindGnu;

    /* ar rcs lib.a @lib.a.rsp (GN's archives): the file's words, as llvm-ar reads them */
    common::ResponseMemory *rsp = nullptr;
    common::ResponseMemory **rsp_keep = &rsp;
    common::ScopeExit rsp_free{[&] { ar_response_free(&rsp_keep); }};
    {
        const char *__file = nullptr;
        if (cwd) {
            __file = cwd;
        } else {
            __file = ".";
        }
        port::Directory dir(__file);

        if (dir)
            common::response_files_expand(&argc, &argv, dir.dir(), &rsp);
    }
    if (!(files = static_cast<char **>(
              calloc(static_cast<size_t>(argc), sizeof(*files)))))
        return 1;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strcmp(a, "--thin")) {
            thin = true;
        } else if (ops) {
            if ((before || after) && !relpos)
                relpos = a;
            else if (!archive)
                archive = a;
            else
                files[nfiles++] = argv[i];
        } else {
            if (a[0] == '-') {
                ops = a + 1;
            } else {
                ops = a;
            }
            for (const char *c = ops; *c; c++) {
                switch (*c) {
                case 'r':
                case 'm':
                case 't':
                case 'p':
                case 'x':
                case 'd':
                case 'q':
                    if (op && op != *c) {
                        utils::error_report(
                            &q, "ar: error: %s%s\n",
                            "only one operation may be specified", "");
                        return rc;
                    }
                    op = *c;
                    break;
                case 'c':
                    create = true;
                    break;
                case 'P':
                    fullpath = true;
                    break;
                case 'D':
                    q.real_times = false;
                    break;
                case 'U':
                    q.real_times = true;
                    break;
                case 'u':
                    break;
                case 's':
                    symtab = true, sflag = true;
                    break;
                case 'S':
                    symtab = false;
                    break;
                case 'T':
                    thin = true;
                    break;
                case 'i':
                case 'b':
                    before = true;
                    break;
                case 'a':
                    after = true;
                    break;
                default:
                    utils::error_report(
                        &q, "ar: error: unsupported modifier '%.1s' in '%s'\n",
                        c, ops);
                    return rc;
                }
            }
        }
    }
    if (q.real_times)
        q.now = static_cast<int64_t>(time(nullptr));
    if (!op && sflag)
        op =
            'r'; /* "ar s A": only the symbol table rewritten (r with no files) */
    if (!op || !archive) {
        utils::error_report(&q, "ar: error: %s%s\n",
                            "expected an operation and an archive", "");
        return rc;
    }
    if (!(archive_abs = utils::path_normalize(cwd, archive)) ||
        !(q.directory = utils::path_directory(archive_abs)))
        return rc;

    if (port::file_map(archive_abs, &d, &st)) {
        have_old = true;
        if (common::archive_format_detect(d.p, d.n) ==
            common::VarchiveFormatRegular) {
            if (op == 't' || op == 'p' || op == 'x') {
                return utils::regular_archive_operate(&q, &d, archive, op,
                                                      files, nfiles);
            }
            if (!utils::regular_archive_read(&q, &d, archive, &old, &format))
                return rc;
            regular_old = true;
        }
        if (!regular_old) {
            if (!utils::thin_archive_read(&q, archive_abs, archive, &d, &old))
                return rc;
            thin = true;
        }
    } else if (errno != ENOENT || (op != 'r' && op != 'q')) {
        utils::error_report(&q, "ar: error: %s: %s\n", archive,
                            strerror(errno));
        return rc;
    }

    if (op == 't') {
        /* the archive argument's directory, then the stored name */
        const char *s = strrchr(archive, '/');
        size_t dl = 0;
        if (s) {
            dl = static_cast<size_t>(s - archive);
        } else {
            dl = 0;
        }
        common::Buffer b = VBUFFER_STICKY_INIT;
        common::ScopeExit b_finish{[&] { ar_buffer_finish(&b); }};

        for (const auto &member : old.members_range()) {
            if (s) {
                size_t selected = 0;
                if (dl) {
                    selected = dl;
                } else {
                    selected = 1;
                }
                common::buffer_append(&b, archive, selected);
                if (dl)
                    common::buffer_append(&b, "/", 1);
            }
            common::buffer_string_append(&b, member.name);
            common::buffer_append(&b, "\n", 1);
        }
        rc = 0;
        for (size_t off = 0; off < b.n;) {
            ptrdiff_t w = port::file_write_bytes(outfd, b.p + off, b.n - off);

            if (w < 0 && errno == EINTR)
                continue;
            if (w <= 0) {
                rc = 1;
                break;
            }
            off += static_cast<size_t>(w);
        }
        if (b.failed)
            rc = 1;
        return rc;
    }
    if (op == 'p' || op == 'x') {
        utils::error_report(&q, "ar: error: %s: %s\n", archive,
                            "p and x only for regular archives (a thin one's "
                            "members are the files)");
        return rc;
    }
    if (regular_old && thin) {
        utils::error_report(&q, "ar: error: %s: %s\n", archive,
                            "a regular archive cannot be made thin");
        return rc;
    }
    if (op == 'd' && thin) {
        utils::error_report(&q, "ar: error: %s%s\n",
                            "d is only supported for regular archives", "");
        return rc;
    }
    if (!thin && op == 'm' && !have_old) {
        utils::error_report(&q, "ar: error: %s: %s\n", archive,
                            strerror(ENOENT));
        return rc;
    }
    (void)create;
    q.thin = thin;

    {
        /* llvm-ar's computeNewArchiveMembers for r and m */
        common::AutoFree used = static_cast<bool *>(
            calloc(static_cast<size_t>(nfiles + 1), sizeof(bool)));
        long insert = -1;

        if (!used)
            return rc;
        for (auto &member : old.members_range()) {
            utils::Member *m = &member;
            int match = -1;

            if (relpos && !strcmp(m->name, relpos))
                insert = static_cast<long>(res.count) + (after ? 1 : 0);
            for (i = 0; i < nfiles && match < 0; i++) {
                char *fa = nullptr;

                if (used[i])
                    continue;
                if (op == 'q')
                    break; /* q appends, replacing nothing */
                if (!m->absolute_name) { /* regular: the stored basename, never a full path (llvm-ar) */
                    if (!fullpath &&
                        !strcmp(utils::path_base(files[i]), m->name))
                        match = i;
                    continue;
                }
                fa = utils::path_normalize(cwd, files[i]);
                if (fa && !strcmp(fa, m->absolute_name))
                    match = i;
                free(fa);
            }
            if (match < 0) {
                utils::member_list_push(&res, *m);
            } else if (op == 'd') {
                used[match] = true;
                free(m->name);
                free(m->absolute_name);
            } else if (op == 'm') {
                utils::member_list_push(&moved, *m);
                used[match] = true;
            } else {
                /* r: the new file takes the old member's place */
                utils::MemberList nw = {.members = nullptr};

                used[match] = true;
                if (!utils::member_file_add(&q, files[match], &nw)) {
                    ar_member_list_free(&nw);
                    return rc;
                }
                for (const auto &entry : nw.members_range())
                    utils::member_list_push(&res, entry);
                free(nw.members);
                free(m->name);
                free(m->absolute_name);
            }
            m->name = m->absolute_name = nullptr;
        }
        if (op == 'm') {
            if (relpos && insert < 0) {
                utils::error_report(&q, "ar: error: %s%s\n",
                                    "insertion point not found", "");
                return rc;
            }
            for (i = 0; i < nfiles; i++)
                if (!used[i]) {
                    utils::error_report(&q, "ar: error: %s: %s\n", files[i],
                                        "no such member in the archive");
                    return rc;
                }
            if (insert < 0)
                insert = static_cast<long>(res.count);
            for (size_t j = 0; j < moved.count; j++)
                utils::member_list_push(&res, VCC_LITERAL(utils::Member, 0));
            memmove(res.members + insert + moved.count, res.members + insert,
                    (res.count - moved.count - static_cast<size_t>(insert)) *
                        sizeof(utils::Member));
            memcpy(res.members + insert, moved.members,
                   moved.count * sizeof(utils::Member));
            free(moved.members);
            moved.members = nullptr;
            moved.count = 0;
        } else if (op != 'd') {
            for (i = 0; i < nfiles; i++)
                if (!used[i] && !utils::member_file_add(&q, files[i], &res)) {
                    return rc;
                }
        }
    }
    if (!thin && !regular_old && res.count) {
        /* a new regular archive: llvm-ar's format from its first member (GNU for ELF,
		   COFF for COFF, BSD for Mach-O; for anything else the host's: BSD on macOS) */
        port::FileMapping fm;

        if (!utils::member_map(&res.members[0], &fm)) {
            utils::error_report(&q, "ar: error: %s: %s\n", res.members[0].name,
                                strerror(errno));
            return rc;
        }
        kind = utils::kind_of_member(fm.p, fm.n);
        utils::member_unmap(&res.members[0], &fm);
    } else if (regular_old) {
        /* llvm-ar keeps the old archive's format; one with no symbol table could
		   have been COFF, and is when its first member now is */
        if (format.bsd) {
            kind = utils::ArKindBsd;
        } else if (format.coff) {
            kind = utils::ArKindCoff;
        } else {
            kind = utils::ArKindGnu;
        }
        if (kind == utils::ArKindGnu && !format.symbol_table && res.count) {
            port::FileMapping fm;

            if (!utils::member_map(&res.members[0], &fm)) {
                utils::error_report(&q, "ar: error: %s: %s\n",
                                    res.members[0].name, strerror(errno));
                return rc;
            }
            if (utils::kind_of_member(fm.p, fm.n) == utils::ArKindCoff)
                kind = utils::ArKindCoff;
            utils::member_unmap(&res.members[0], &fm);
        }
    }
    if (!q.failed && utils::archive_write(&q, archive_abs, archive, &res,
                                          symtab, thin, kind))
        rc = 0;
    return rc;
}

} // namespace utils
