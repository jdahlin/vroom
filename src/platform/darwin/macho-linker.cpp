/*
 * vld for macOS host programs: arm64 Mach-O MH_OBJECT files -> an MH_EXECUTE
 * that dyld runs, without ld64.  ld_main() hands a link here when its first
 * input is Mach-O.
 *
 * Scope is what vcc's Mach-O objects (macho.c) and the kernel's host
 * programs need:
 *   - inputs: MH_OBJECT arm64 objects; sections __TEXT,* and __DATA,*
 *     (zerofill included); debug and __LD sections are dropped;
 *   - relocations: UNSIGNED (64-bit pointers), BRANCH26, PAGE21,
 *     PAGEOFF12, GOT_LOAD_PAGE21/PAGEOFF12, ADDEND; always extern (macho.c
 *     relocates against symbols);
 *   - libraries: libSystem only (-lc -lm -lpthread -ldl -lSystem are all
 *     libSystem); undefined symbols must be exported by the SDK's
 *     libSystem.B.tbd (arm64e targets, which arm64 links against).
 *
 * Output, in ld64's arrangement: __PAGEZERO, __TEXT (headers, __text,
 * __stubs, constant sections), __DATA_CONST (__got), __DATA, __LINKEDIT
 * (chained fixups in DYLD_CHAINED_PTR_64_OFFSET, an exports trie with
 * __mh_execute_header, symbol table, indirect symbols, ad-hoc linker
 * signature: SHA-256 per 4 KiB page as codesign -s - would).  Calls to
 * imports go through 12-byte stubs that load the import's __got slot; GOT
 * loads of symbols defined in the link are relaxed to ADRP+ADD, as ld64
 * does, so local data needs no rebase.
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "common/attributes.h"
#include "port/fd.h"
#include "common/literal.h"
#include "ld/ld.h"
#include "common/digest.h"
#include "common/string-index.h"

#include <errno.h>
#include "port/sync.h"
#include "port/task.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/span.h"
#include "common/archive-reader.h"
#include "port/process.h"
#include <unistd.h>

constexpr auto MACHO_NONE = 0xffffffffu;
constexpr auto MACHO_IMAGE_BASE = 0x100000000ull;
constexpr auto MACHO_PAGE_SIZE = 0x4000ull;

namespace ld
{

enum {
    MhMagic64 = 0xfeedfacf,
    CpuArm64 = 0x0100000c,
    MhObject = 1,
    MhExecute = 2,
    LcSegment64 = 0x19,
    LcSymtab = 2,
    LcDysymtab = 0xb,
    LcLoadDylib = 0xc,
    LcLoadDylinker = 0xe,
    LcUuid = 0x1b,
    LcCodeSignature = 0x1d,
    LcBuildVersion = 0x32,
    LcMain = 0x80000028,
    LcDyldExportsTrie = 0x80000033,
    LcDyldChainedFixups = 0x80000034,
    LcSourceVersion = 0x2a,
    NExt = 1,
    NType = 0xe,
    NUndf = 0,
    NAbs = 2,
    NSect = 0xe,
    NStab = 0xe0,
    NPext = 0x10,
    NWeakRef = 0x40,
    NWeakDef = 0x80,
    SZerofill = 1,
    SNonLazySymbolPointers = 6,
    SSymbolStubs = 8,
    SGbZerofill = 0xc,
    SThreadLocalRegular = 0x11,
    SThreadLocalZerofill = 0x12,
    SThreadLocalVariables = 0x13,
    SAttrPureInstructions = 0x80000000,
    SAttrSomeInstructions = 0x400,
    SAttrDebug = 0x02000000,
    RUnsigned = 0,
    RSubtractor = 1,
    RBranch26 = 2,
    RPage21 = 3,
    RPageoff12 = 4,
    RGotPage21 = 5,
    RGotPageoff12 = 6,
    RPointerToGot = 7,
    RTlvpPage21 = 8,
    RTlvpPageoff12 = 9,
    RAddend = 10,
};

struct MachoSectionHeader {
    char section_name[16], segment_name[16];
    uint64_t address, size;
    uint32_t offset, align, relocations_offset, relocation_count, flags,
        reserved1, reserved2, reserved3;
};
struct MachoNlist {
    uint32_t string_index;
    uint8_t type, section_number;
    uint16_t description;
    uint64_t value;
};
struct MachoRelocation {
    int32_t address;
    uint32_t info;
};

struct MachoObject {
    const char *path;
    uint8_t *file_bytes;
    size_t size;
    MachoSectionHeader *sections;
    uint32_t section_count;
    uint32_t *
        output_sections; /* per section: output section or MACHO_NONE (dropped) */
    uint64_t *section_offsets; /* per section: offset in its output section */
    const MachoNlist *symbols;
    uint32_t symbol_count;
    const char *string_table;
    uint32_t string_table_size;
    uint32_t
        *global_ids; /* per symbol: global id (external ones) or MACHO_NONE */
    uint32_t minimum_os_version;
    bool borrowed; /* an archive member: file_bytes belongs to the archive */
};

enum { SegText, SegDataConst, SegData, SegLinkedit, MachoSegmentCount };
struct MachoOutputSection {
    char segment_name[16], name[16];
    int segment_index;
    uint32_t flags, align; /* align: bytes */
    uint64_t size, address, file_offset;
    bool zerofill;
    uint8_t *data; /* output image pointer once laid out */
};

struct MachoGlobalSymbol {
    const char *name;
    uint32_t object, symbol; /* definition, or MACHO_NONE */
    bool weak, common;
    bool
        strong_reference; /* some object references it without weak_reference */
    uint64_t common_size; /* common: size */
    uint32_t common_alignment;
    uint32_t import_index;           /* index in imports, or MACHO_NONE */
    uint32_t got_slot, stub_slot;    /* slots, or MACHO_NONE */
    uint32_t first_reference_object; /* first referencing object */
    uint64_t address;                /* final address of a definition */
};
struct MachoFixup {
    uint64_t address;
    uint64_t value;
}; /* val: bind import + 1 << 63, or rebase target */

/*
 * One Mach-O link's state, created by macho_link and freed by
 * macho_context_destroy.  The libSystem export table below is process-wide
 * (read once, by macho_libsystem_load).
 */
struct MachoContext {
    ld::Diagnostics
        diagnostics; /* at most 20 errors, without lld's announcement */
    MachoObject *objects;
    uint32_t object_count;
    uint32_t
        object_capacity; /* (the inputs and the members all the archives may add) */
    std::array<uint8_t *, 8>
        archive_bytes; /* the loaded archives (their members borrow) */
    uint32_t archive_count;
    MachoOutputSection *output_sections;
    uint32_t output_section_count, output_section_capacity;
    uint32_t text_section, stubs_section,
        got_section; /* output sections, or MACHO_NONE */
    MachoGlobalSymbol *globals;
    uint32_t global_count, global_capacity;
    common::StringIndex global_index; /* name -> id */
    MachoFixup *fixups;
    uint32_t fixup_count, fixup_capacity;
    uint32_t *imports; /* global ids */
    uint32_t import_count, import_capacity;
    uint32_t got_count, stub_count;
    uint32_t *got_globals, *stub_globals; /* slot -> global */
    bool
        has_tlv; /* a __thread_vars section: the header needs MH_HAS_TLV_DESCRIPTORS,
                     or dyld never registers the image's TLV template */
    uint64_t tlv_template_base,
        tlv_template_end; /* __thread_data/__thread_bss, contiguous: a
                              descriptor's init pointer is this range's
                              offset, not an absolute (rebased) address */
};

static void macho_error_report(MachoContext *ctx, const char *fmt, ...)
    VFORMAT(2, 3);
static void macho_error_report(MachoContext *ctx, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    ld::diagnostic_report(&ctx->diagnostics, "error", fmt, ap);
    va_end(ap);
}

static void *macho_alloc(MachoContext *ctx, size_t n)
{
    size_t __size = 0;
    if (n) {
        __size = n;
    } else {
        __size = 1;
    }
    void *p = calloc(1, __size);
    if (!p) {
        fputs("vld: out of memory\n", ctx->diagnostics.error_stream);
        exit(1);
    }
    return p;
}
#define MACHO_VECTOR_GROW(v, n, cap)                                           \
    do {                                                                       \
        if ((n) >= (cap)) {                                                    \
            (cap) = (cap) ? 2 * (cap) : 16;                                    \
            (v) = (decltype(v))realloc((v), (cap) * sizeof(*(v)));             \
            if (!(v)) {                                                        \
                fputs("vld: out of memory\n", ctx->diagnostics.error_stream);  \
                exit(1);                                                       \
            }                                                                  \
        }                                                                      \
    } while (0)

static inline uint32_t macho_u32_load(const void *p)
{
    uint32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}
static inline void macho_u32_store(void *p, uint32_t v)
{
    memcpy(p, &v, 4);
}
static inline void macho_u64_store(void *p, uint64_t v)
{
    memcpy(p, &v, 8);
}
static inline void macho_u32_store_big_endian(uint8_t *p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v >> 24);
    p[1] = static_cast<uint8_t>(v >> 16);
    p[2] = static_cast<uint8_t>(v >> 8);
    p[3] = static_cast<uint8_t>(v);
}
static inline void macho_u64_store_big_endian(uint8_t *p, uint64_t v)
{
    macho_u32_store_big_endian(p, v >> 32);
    macho_u32_store_big_endian(p + 4, static_cast<uint32_t>(v));
}
static inline uint64_t macho_value_align_up(uint64_t v, uint64_t a)
{
    return (v + a - 1) & ~(a - 1);
}

/* ---------------- inputs ---------------- */

/* output sections */

static uint32_t macho_output_section_get(MachoContext *ctx, const char *seg,
                                         const char *name, uint32_t flags)
{
    for (uint32_t i = 0; i < ctx->output_section_count; i++)
        if (!strncmp(ctx->output_sections[i].segment_name, seg, 16) &&
            !strncmp(ctx->output_sections[i].name, name, 16))
            return i;
    MACHO_VECTOR_GROW(ctx->output_sections, ctx->output_section_count,
                      ctx->output_section_capacity);
    MachoOutputSection *o = &ctx->output_sections[ctx->output_section_count];
    memset(o, 0, sizeof *o);
    strncpy(o->segment_name, seg, 16);
    strncpy(o->name, name, 16);
    o->flags = flags;
    o->align = 1;
    uint32_t t = flags & 0xff;
    o->zerofill = t == ld::SZerofill || t == ld::SGbZerofill ||
                  t == ld::SThreadLocalZerofill;
    if (!strncmp(seg, "__TEXT", 16)) {
        o->segment_index = ld::SegText;
    } else if (!strncmp(seg, "__DATA_CONST", 16)) {
        o->segment_index = ld::SegDataConst;
    } else {
        o->segment_index = ld::SegData;
    }
    return ctx->output_section_count++;
}

/* globals */

/* a global's name, for the name table */
static const char *macho_global_name(const void *globals, uint32_t id,
                                     uint32_t *length)
{
    const char *s = (static_cast<const MachoGlobalSymbol *>(globals))[id].name;
    *length = static_cast<uint32_t>(strlen(s));
    return s;
}
/* the id of the global called name; a new one when add, else MACHO_NONE */
static uint32_t macho_global_find_or_add(MachoContext *ctx, const char *name,
                                         bool add)
{
    uint32_t id = common::string_index_find(
        &ctx->global_index, ctx->globals, macho_global_name, name,
        static_cast<uint32_t>(strlen(name)));
    if (id != VSTRING_INDEX_NONE)
        return id;
    if (!add)
        return MACHO_NONE;
    MACHO_VECTOR_GROW(ctx->globals, ctx->global_count, ctx->global_capacity);
    MachoGlobalSymbol *g = &ctx->globals[ctx->global_count];
    memset(g, 0, sizeof *g);
    g->name = name;
    g->object = g->symbol = g->import_index = g->got_slot = g->stub_slot =
        g->first_reference_object = MACHO_NONE;
    common::string_index_add(&ctx->global_index, ctx->globals,
                             macho_global_name, ctx->global_count);
    return ctx->global_count++;
}

/* ---------------- libSystem exports (SDK .tbd) ---------------- */

static const char *macho_sdk_root_find()
{
    const char *s = getenv("SDKROOT");
    if (s && *s) {
        return s;
    }
    return "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk";
}

static char *macho_libsystem_text; /* libSystem.B.tbd, NUL-terminated */
static common::StringIndex
    macho_export_index; /* exported names, by their offset in the tbd text */

/* an exported name: its offset in the tbd text, where it ends in a NUL */
static const char *macho_export_name(const void *text, uint32_t offset,
                                     uint32_t *length)
{
    const char *s = static_cast<const char *>(text) + offset;
    *length = static_cast<uint32_t>(strlen(s));
    return s;
}
static uint32_t macho_sdk_version; /* SDKSettings "Version", xxxx.yy.zz */

static char *macho_file_read(MachoContext *ctx, const char *path, size_t *n)
{
    int fd = port::file_open_read(path);
    if (fd < 0)
        return nullptr;
    port::FileStat st{};
    if (port::file_stat(fd, &st)) {
        port::file_close(fd);
        return nullptr;
    }
    char *b = static_cast<char *>(
        macho_alloc(ctx, static_cast<size_t>(st.st_size) + 1));
    size_t got = 0;
    while (got < static_cast<size_t>(st.st_size)) {
        ptrdiff_t r = port::file_read_bytes(
            fd, b + got, static_cast<size_t>(st.st_size) - got);
        if (r <= 0)
            break;
        got += static_cast<size_t>(r);
    }
    port::file_close(fd);
    b[got] = 0;
    if (n)
        *n = got;
    return b;
}

static uint32_t macho_version_parse(const char *s)
{
    char *end = nullptr;
    uint32_t x = static_cast<uint32_t>(strtoul(s, &end, 10)) << 16;

    if (*end == '.')
        x |= (static_cast<uint32_t>(strtoul(end + 1, &end, 10)) & 0xff) << 8;
    if (*end == '.')
        x |= static_cast<uint32_t>(strtoul(end + 1, &end, 10)) & 0xff;
    return x;
}

/*
 * The symbols of every `symbols:`, `weak-symbols:` and
 * `thread-local-symbols:` list whose `targets:` include an arm64 macOS
 * target, over all documents (libSystem and its re-exported libraries).
 * Names are NUL-terminated in place.
 */
static bool macho_libsystem_read(MachoContext *ctx)
{
    std::array<char, 1024> path{};
    snprintf(path.data(), sizeof path, "%s/usr/lib/libSystem.B.tbd",
             macho_sdk_root_find());
    size_t n = 0;
    if (!(macho_libsystem_text = macho_file_read(ctx, path.data(), &n))) {
        macho_error_report(ctx, "cannot read %s: %s", path.data(),
                           strerror(errno));
        return false;
    }
    snprintf(path.data(), sizeof path, "%s/SDKSettings.json",
             macho_sdk_root_find());
    char *js = macho_file_read(ctx, path.data(), nullptr);
    const char *v = nullptr;
    if (js) {
        v = strstr(js, R"("Version":")");
    } else {
        v = nullptr;
    }
    if (v) {
        macho_sdk_version = macho_version_parse(v + 11);
    } else {
        macho_sdk_version = 0;
    }
    free(js);
    bool arm = false;
    char *p = macho_libsystem_text, *end = macho_libsystem_text + n;
    while (p < end) {
        char *line = p, *nl = static_cast<char *>(
                            memchr(p, '\n', static_cast<size_t>(end - p)));
        char *le = nullptr;
        if (nl) {
            le = nl;
        } else {
            le = end;
        }
        if (nl) {
            p = nl + 1;
        } else {
            p = end;
        }
        char *k = line;
        while (k < le && (*k == ' ' || *k == '-'))
            k++;
        bool syms = false;
        if (!strncmp(k, "targets:", 8)) {
            /* the list may continue on following lines up to ']' */
            char *close = static_cast<char *>(
                memchr(k, ']', static_cast<size_t>(end - k)));
            arm = false;
            for (char *q = k; close && q < close; q++)
                if (!strncmp(q, "arm64-macos", 11) ||
                    !strncmp(q, "arm64e-macos", 12))
                    arm = true;
            if (close) {
                if (memchr(close, '\n', static_cast<size_t>(end - close))) {
                    p = static_cast<char *>(memchr(
                            close, '\n', static_cast<size_t>(end - close))) +
                        1;
                } else {
                    p = end;
                }
            }
            continue;
        }
        if (!strncmp(k, "symbols:", 8) || !strncmp(k, "weak-symbols:", 13) ||
            !strncmp(k, "thread-local-symbols:", 21))
            syms = true;
        if (!syms)
            continue;
        char *q =
            static_cast<char *>(memchr(k, '[', static_cast<size_t>(le - k)));
        if (!q)
            continue;
        q++;
        for (;;) {
            while (q < end && (*q == ' ' || *q == '\n' || *q == ','))
                q++;
            if (q >= end || *q == ']')
                break;
            char *b = q, *e = nullptr;
            if (*q == '\'') {
                b = ++q;
                e = static_cast<char *>(
                    memchr(q, '\'', static_cast<size_t>(end - q)));
                if (!e)
                    break;
                q = e + 1;
            } else {
                while (q < end && *q != ',' && *q != ']' && *q != ' ' &&
                       *q != '\n')
                    q++;
                e = q;
            }
            char save = *e;
            *e = 0;
            if (arm && e > b) {
                auto at = static_cast<uint32_t>(b - macho_libsystem_text);
                if (common::string_index_find(
                        &macho_export_index, macho_libsystem_text,
                        macho_export_name, b,
                        static_cast<uint32_t>(e - b)) == VSTRING_INDEX_NONE)
                    common::string_index_add(&macho_export_index,
                                             macho_libsystem_text,
                                             macho_export_name, at);
            }
            if (save == ']') {
                break;
            }
            if (e == q && save != ']')
                q = e + 1;
        }
        if (memchr(q, '\n', static_cast<size_t>(end - q))) {
            p = static_cast<char *>(
                    memchr(q, '\n', static_cast<size_t>(end - q))) +
                1;
        } else {
            p = end;
        }
    }
    return true;
}

/* the export table, read by the first link that needs it; links run concurrently, so the
   first one reads it under a lock and the others wait for it */
static bool macho_libsystem_load(MachoContext *ctx)
{
    static port::Mutex lock = PORT_MUTEX_INIT;
    port::task_mutex_lock(&lock);
    bool ok = macho_libsystem_text || macho_libsystem_read(ctx);
    port::mutex_unlock(&lock);
    return ok;
}

static bool macho_libsystem_is_exported(const char *name)
{
    return common::string_index_find(
               &macho_export_index, macho_libsystem_text, macho_export_name,
               name, static_cast<uint32_t>(strlen(name))) != VSTRING_INDEX_NONE;
}

/* ---------------- reading objects ---------------- */

static bool macho_object_read(MachoContext *ctx, MachoObject *o)
{
    const uint8_t *b = o->file_bytes;
    if (o->size < 32 || macho_u32_load(b) != ld::MhMagic64 ||
        macho_u32_load(b + 4) != ld::CpuArm64 ||
        macho_u32_load(b + 12) != ld::MhObject) {
        macho_error_report(ctx, "%s: not an arm64 Mach-O object", o->path);
        return false;
    }
    uint32_t ncmds = macho_u32_load(b + 16),
             sizeofcmds = macho_u32_load(b + 20);
    if (32 + static_cast<uint64_t>(sizeofcmds) > o->size) {
        macho_error_report(ctx, "%s: truncated load commands", o->path);
        return false;
    }
    const uint8_t *lc = b + 32;
    for (uint32_t i = 0; i < ncmds; i++) {
        uint32_t cmd = macho_u32_load(lc), sz = macho_u32_load(lc + 4);
        if (sz < 8 || lc + sz > b + 32 + sizeofcmds) {
            macho_error_report(ctx, "%s: bad load command", o->path);
            return false;
        }
        if (cmd == ld::LcSegment64) {
            uint32_t ns = macho_u32_load(lc + 64);
            if (72 + static_cast<uint64_t>(ns) * 80 > sz) {
                macho_error_report(ctx, "%s: bad segment", o->path);
                return false;
            }
            o->sections = static_cast<MachoSectionHeader *>(
                macho_alloc(ctx, ns * sizeof(MachoSectionHeader)));
            memcpy(o->sections, lc + 72, ns * sizeof(MachoSectionHeader));
            o->section_count = ns;
        } else if (cmd == ld::LcSymtab) {
            uint32_t symoff = macho_u32_load(lc + 8),
                     nsyms = macho_u32_load(lc + 12),
                     stroff = macho_u32_load(lc + 16),
                     strsize = macho_u32_load(lc + 20);
            if (static_cast<uint64_t>(symoff) +
                        static_cast<uint64_t>(nsyms) * 16 >
                    o->size ||
                static_cast<uint64_t>(stroff) + strsize > o->size) {
                macho_error_report(ctx, "%s: bad symbol table", o->path);
                return false;
            }
            o->symbols = static_cast<const MachoNlist *>(
                static_cast<const void *>(b + symoff));
            o->symbol_count = nsyms;
            o->string_table = reinterpret_cast<const char *>(b) + stroff;
            o->string_table_size = strsize;
        } else if (cmd == ld::LcBuildVersion) {
            o->minimum_os_version = macho_u32_load(lc + 12);
        }
        lc += sz;
    }
    for (auto &section : common::vspan(o->sections, o->section_count)) {
        MachoSectionHeader *x = &section;
        uint32_t t = x->flags & 0xff;
        bool zf = t == ld::SZerofill || t == ld::SGbZerofill ||
                  t == ld::SThreadLocalZerofill;
        if (!zf && static_cast<uint64_t>(x->offset) + x->size > o->size) {
            macho_error_report(ctx, "%s: section %.16s out of range", o->path,
                               x->section_name);
            return false;
        }
        if (static_cast<uint64_t>(x->relocations_offset) +
                static_cast<uint64_t>(x->relocation_count) * 8 >
            o->size) {
            macho_error_report(ctx, "%s: relocations of %.16s out of range",
                               o->path, x->section_name);
            return false;
        }
    }
    return true;
}

static const char *macho_object_symbol_name(const MachoObject *o, uint32_t i)
{
    uint32_t x = o->symbols[i].string_index;
    if (x < o->string_table_size) {
        return o->string_table + x;
    }
    return "";
}

/* ---------------- the link ---------------- */

static void macho_fixup_add(MachoContext *ctx, uint64_t addr, uint64_t val)
{
    MACHO_VECTOR_GROW(ctx->fixups, ctx->fixup_count, ctx->fixup_capacity);
    ctx->fixups[ctx->fixup_count++] = VCC_LITERAL(MachoFixup, addr, val);
}

static uint32_t macho_import_index(MachoContext *ctx, uint32_t g)
{
    if (ctx->globals[g].import_index == MACHO_NONE) {
        MACHO_VECTOR_GROW(ctx->imports, ctx->import_count,
                          ctx->import_capacity);
        ctx->globals[g].import_index = ctx->import_count;
        ctx->imports[ctx->import_count++] = g;
    }
    return ctx->globals[g].import_index;
}
static uint32_t macho_got_slot_index(MachoContext *ctx, uint32_t g)
{
    if (ctx->globals[g].got_slot == MACHO_NONE) {
        ctx->globals[g].got_slot = ctx->got_count++;
        ctx->got_globals = static_cast<uint32_t *>(
            realloc(ctx->got_globals, ctx->got_count * sizeof(uint32_t)));
        ctx->got_globals[ctx->got_count - 1] = g;
    }
    return ctx->globals[g].got_slot;
}
static uint32_t macho_stub_index(MachoContext *ctx, uint32_t g)
{
    if (ctx->globals[g].stub_slot == MACHO_NONE) {
        macho_got_slot_index(ctx, g);
        ctx->globals[g].stub_slot = ctx->stub_count++;
        ctx->stub_globals = static_cast<uint32_t *>(
            realloc(ctx->stub_globals, ctx->stub_count * sizeof(uint32_t)));
        ctx->stub_globals[ctx->stub_count - 1] = g;
    }
    return ctx->globals[g].stub_slot;
}

/* address of symbol i of object o (defined), or of the global it resolves to */
struct MachoTarget {
    bool is_import;
    uint32_t global;
    uint64_t address;
};

static uint64_t macho_local_symbol_address(MachoContext *ctx,
                                           const MachoObject *o, uint32_t i)
{
    const MachoNlist *n = &o->symbols[i];
    if ((n->type & ld::NType) == ld::NAbs)
        return n->value;
    uint32_t s = n->section_number - 1u;
    if (s >= o->section_count || o->output_sections[s] == MACHO_NONE)
        return 0;
    return ctx->output_sections[o->output_sections[s]].address +
           o->section_offsets[s] + (n->value - o->sections[s].address);
}

static bool macho_relocation_target_find(MachoContext *ctx,
                                         const MachoObject *o, uint32_t symi,
                                         MachoTarget *t)
{
    if (symi >= o->symbol_count) {
        macho_error_report(ctx, "%s: bad relocation symbol", o->path);
        return false;
    }
    t->is_import = false;
    t->global = o->global_ids[symi];
    if (t->global == MACHO_NONE) {
        t->address = macho_local_symbol_address(ctx, o, symi);
        return true;
    }
    MachoGlobalSymbol *g = &ctx->globals[t->global];
    if (g->import_index != MACHO_NONE) {
        t->is_import = true;
        return true;
    }
    t->address = g->address;
    return true;
}

static int macho_load_store_scale(uint32_t ins)
{
    /* load/store (unsigned immediate): size in 31:30; 128-bit vector when opc<1> and size 00 */
    if ((ins & 0x3b000000) != 0x39000000)
        return 0;
    int sz = static_cast<int>(ins >> 30);
    if (sz == 0 && (ins & 0x04800000) == 0x04800000)
        return 4;
    return sz;
}

static void macho_page21_store(MachoContext *ctx, uint8_t *loc, uint64_t s,
                               uint64_t p, const char *path)
{
    int64_t d = static_cast<int64_t>((s & ~0xfffull) - (p & ~0xfffull)) >> 12;
    if (d < -(1 << 20) || d >= (1 << 20))
        macho_error_report(ctx, "%s: ADRP out of range", path);
    uint32_t ins = macho_u32_load(loc) & ~(0x60000000u | 0x00ffffe0u);
    macho_u32_store(loc, ins | static_cast<uint32_t>(d & 3) << 29 |
                             static_cast<uint32_t>((d >> 2) & 0x7ffff) << 5);
}
static void macho_lo12_store(uint8_t *loc, uint64_t s)
{
    uint32_t ins = macho_u32_load(loc);
    int sh = macho_load_store_scale(ins);
    uint32_t imm = static_cast<uint32_t>(s & 0xfff) >> sh;
    macho_u32_store(loc, (ins & ~(0xfffu << 10)) | imm << 10);
}

/* pass over all relocations: kind 0 scans (stubs, GOT slots, fixups), 1 applies */
static void macho_relocations_process(MachoContext *ctx, int pass, uint8_t *img)
{
    for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
        MachoObject *o = &ctx->objects[oi];
        for (uint32_t s = 0; s < o->section_count; s++) {
            MachoSectionHeader *x = &o->sections[s];
            if (o->output_sections[s] == MACHO_NONE || !x->relocation_count)
                continue;
            MachoOutputSection *os =
                &ctx->output_sections[o->output_sections[s]];
            const auto *r =
                static_cast<const MachoRelocation *>(static_cast<const void *>(
                    o->file_bytes + x->relocations_offset));
            uint64_t secaddr = os->address + o->section_offsets[s];
            uint8_t *sb = nullptr;
            if (pass) {
                sb = img + os->file_offset + o->section_offsets[s];
            } else {
                sb = nullptr;
            }
            int64_t addend = 0;
            for (const auto &relocation :
                 common::vspan(r, x->relocation_count)) {
                uint32_t a = static_cast<uint32_t>(relocation.address),
                         info = relocation.info;
                uint32_t symnum = info & 0xffffff, pcrel = (info >> 24) & 1,
                         len = (info >> 25) & 3;
                uint32_t ext = (info >> 27) & 1, type = info >> 28;
                if (static_cast<int32_t>(a) < 0 || a + (1u << len) > x->size) {
                    macho_error_report(ctx, "%s: relocation outside %.16s",
                                       o->path, x->section_name);
                    continue;
                }
                if (type == ld::RAddend) {
                    addend = static_cast<int32_t>(symnum << 8) >> 8;
                    continue;
                }
                if (!ext) {
                    macho_error_report(
                        ctx,
                        "%s: section-relative relocations are not supported",
                        o->path);
                    continue;
                }
                MachoTarget t{};
                if (!macho_relocation_target_find(ctx, o, symnum, &t))
                    continue;
                uint64_t p = secaddr + a;
                uint8_t *loc = nullptr;
                if (sb) {
                    loc = sb + a;
                } else {
                    loc = nullptr;
                }
                int64_t a_value = addend;
                addend = 0;
                switch (type) {
                case ld::RUnsigned: {
                    if (len != 3 || pcrel) {
                        macho_error_report(ctx,
                                           "%s: UNSIGNED relocation of %u "
                                           "bytes is not supported",
                                           o->path, 1u << len);
                        break;
                    }
                    if (os->zerofill) {
                        macho_error_report(
                            ctx, "%s: a relocation in zerofill section %.16s",
                            o->path, x->section_name);
                        break;
                    }
                    int64_t inplace = 0;
                    memcpy(&inplace, o->file_bytes + x->offset + a, 8);
                    bool in_template = !t.is_import && ctx->has_tlv &&
                                       t.address >= ctx->tlv_template_base &&
                                       t.address < ctx->tlv_template_end;
                    bool in_descriptor =
                        (os->flags & 0xff) == ld::SThreadLocalVariables;
                    if (!pass && in_template && !in_descriptor) {
                        macho_error_report(
                            ctx,
                            "%s: a pointer to a thread-local variable's "
                            "template outside __thread_vars is not supported",
                            o->path);
                        break;
                    }
                    if (!pass && in_template) {
                        /* a TLV descriptor's init-offset field (the third
                         * word of __thread_vars): dyld wants this slot's
                         * value as an offset into the per-thread template
                         * (__thread_data/__thread_bss), a link-time
                         * constant, never a rebased pointer */
                        uint64_t val = t.address - ctx->tlv_template_base +
                                       static_cast<uint64_t>(inplace);
                        memcpy(o->file_bytes + x->offset + a, &val, 8);
                        break;
                    }
                    if (!pass) {
                        if (t.is_import)
                            macho_fixup_add(
                                ctx, p,
                                1ull << 63 |
                                    static_cast<uint64_t>(
                                        ctx->globals[t.global].import_index) |
                                    static_cast<uint64_t>(
                                        static_cast<uint8_t>(inplace))
                                        << 32);
                        else
                            macho_fixup_add(ctx, p,
                                            t.address +
                                                static_cast<uint64_t>(inplace));
                        if (t.is_import && (inplace < 0 || inplace > 255))
                            macho_error_report(
                                ctx, "%s: pointer to %s with addend %lld",
                                o->path, ctx->globals[t.global].name,
                                static_cast<long long>(inplace));
                    }
                    /* the fixup chain is written over the slot later */
                    break;
                }
                case ld::RBranch26: {
                    if (!pass) {
                        if (t.is_import)
                            macho_stub_index(ctx, t.global);
                        break;
                    }
                    uint64_t s_value = 0;
                    if (t.is_import) {
                        s_value =
                            ctx->output_sections[ctx->stubs_section].address +
                            12ull * ctx->globals[t.global].stub_slot;
                    } else {
                        s_value = t.address;
                    }
                    auto d = static_cast<int64_t>(
                        s_value + static_cast<uint64_t>(a_value) - p);
                    if ((d & 3) || d < -(1ll << 27) || d >= (1ll << 27))
                        macho_error_report(ctx, "%s: branch out of range",
                                           o->path);
                    macho_u32_store(
                        loc, (macho_u32_load(loc) & 0xfc000000u) |
                                 (static_cast<uint32_t>(d >> 2) & 0x03ffffffu));
                    break;
                }
                case ld::RPage21:
                case ld::RPageoff12:
                    if (t.is_import) {
                        if (!pass)
                            macho_error_report(
                                ctx, "%s: direct reference to imported %s",
                                o->path, ctx->globals[t.global].name);
                        break;
                    }
                    if (!pass)
                        break;
                    if (type == ld::RPage21)
                        macho_page21_store(ctx, loc,
                                           t.address +
                                               static_cast<uint64_t>(a_value),
                                           p, o->path);
                    else
                        macho_lo12_store(
                            loc, t.address + static_cast<uint64_t>(a_value));
                    break;
                case ld::RTlvpPage21:
                case ld::RTlvpPageoff12:
                    /* TLVP_LOAD_{PAGE21,PAGEOFF12}: the assembler assumed an
                     * indirection it never needs for a TLV variable linked
                     * into this image (there is no cross-dylib TLV import),
                     * so ld64 relaxes the PAGEOFF12 LDR into an ADD, just as
                     * it does for GOT_LOAD_PAGEOFF12 of a non-imported
                     * symbol: x0 ends up holding &__thread_vars entry, not
                     * the 8 bytes stored there */
                    if (t.is_import) {
                        if (!pass)
                            macho_error_report(
                                ctx,
                                "%s: a cross-dylib TLV import is not "
                                "supported",
                                o->path);
                        break;
                    }
                    if (!pass)
                        break;
                    if (type == ld::RTlvpPage21) {
                        macho_page21_store(ctx, loc,
                                           t.address +
                                               static_cast<uint64_t>(a_value),
                                           p, o->path);
                        break;
                    }
                    {
                        uint32_t ins = macho_u32_load(loc);
                        if ((ins & 0xffc00000u) != 0xf9400000u) {
                            macho_error_report(
                                ctx,
                                "%s: TLVP_LOAD_PAGEOFF12 not on a 64-bit LDR",
                                o->path);
                            break;
                        }
                        uint32_t rt = ins & 0x1f, rn = (ins >> 5) & 0x1f;
                        macho_u32_store(
                            loc, 0x91000000u | rt | rn << 5 |
                                     static_cast<uint32_t>(
                                         (t.address +
                                          static_cast<uint64_t>(a_value)) &
                                         0xfff)
                                         << 10);
                    }
                    break;
                case ld::RGotPage21:
                case ld::RGotPageoff12: {
                    if (!pass) {
                        if (t.is_import)
                            macho_import_index(ctx, t.global),
                                macho_got_slot_index(ctx, t.global);
                        break;
                    }
                    if (!t.is_import) {
                        /* relax: ADRP to the symbol, LDR -> ADD (ld64) */
                        if (type == ld::RGotPage21) {
                            macho_page21_store(ctx, loc, t.address, p, o->path);
                        } else {
                            uint32_t ins = macho_u32_load(loc);
                            if ((ins & 0xffc00000u) != 0xf9400000u) {
                                macho_error_report(ctx,
                                                   "%s: GOT_LOAD_PAGEOFF12 not "
                                                   "on a 64-bit LDR",
                                                   o->path);
                                break;
                            }
                            uint32_t rt = ins & 0x1f, rn = (ins >> 5) & 0x1f;
                            macho_u32_store(
                                loc,
                                0x91000000u | rt | rn << 5 |
                                    static_cast<uint32_t>(t.address & 0xfff)
                                        << 10);
                        }
                        break;
                    }
                    uint64_t s_arg =
                        ctx->output_sections[ctx->got_section].address +
                        8ull * ctx->globals[t.global].got_slot;
                    if (type == ld::RGotPage21)
                        macho_page21_store(ctx, loc, s_arg, p, o->path);
                    else
                        macho_lo12_store(loc, s_arg);
                    break;
                }
                default:
                    if (!pass)
                        macho_error_report(
                            ctx, "%s: unsupported relocation type %u in %.16s",
                            o->path, type, x->section_name);
                }
            }
        }
    }
}

/* ---------------- output helpers ---------------- */

struct MachoBuffer {
    uint8_t *bytes;
    size_t length, capacity;
};
static void macho_buffer_append(MachoContext *ctx, MachoBuffer *b,
                                const void *d, size_t n)
{
    if (b->length + n > b->capacity) {
        b->capacity = (b->length + n) * 2 + 256;
        b->bytes = static_cast<uint8_t *>(realloc(b->bytes, b->capacity));
        if (!b->bytes) {
            fputs("vld: out of memory\n", ctx->diagnostics.error_stream);
            exit(1);
        }
    }
    memcpy(b->bytes + b->length, d, n);
    b->length += n;
}
static void macho_buffer_append_u32(MachoContext *ctx, MachoBuffer *b,
                                    uint32_t v)
{
    macho_buffer_append(ctx, b, &v, 4);
}
static void macho_buffer_append_u64(MachoContext *ctx, MachoBuffer *b,
                                    uint64_t v)
{
    macho_buffer_append(ctx, b, &v, 8);
}
static void macho_buffer_append_u16(MachoContext *ctx, MachoBuffer *b,
                                    uint16_t v)
{
    macho_buffer_append(ctx, b, &v, 2);
}
static void macho_buffer_pad(MachoContext *ctx, MachoBuffer *b, size_t a)
{
    static std::array<const uint8_t, 16> z = {0};
    while (b->length % a)
        macho_buffer_append(ctx, b, z.data(), 1);
}

/* the global ids in ids[0..n) in the order of their names (unique, so any
   sort gives one order) */
static void macho_global_ids_sort_by_name(MachoContext *ctx, uint32_t *ids,
                                          uint32_t n)
{
    std::sort(ids, ids + n, [ctx](uint32_t x, uint32_t y) {
        return strcmp(ctx->globals[x].name, ctx->globals[y].name) < 0;
    });
}

struct MachoOutputSymbol {
    const char *name;
    uint64_t address;
    uint8_t type, section;
    uint16_t description;
};

/* ---------------- driver ---------------- */

/* the end of a link: the context and everything it owns */
static void macho_context_destroy(MachoContext *ctx)
{
    for (const auto &object : common::vspan(ctx->objects, ctx->object_count)) {
        if (!object.borrowed)
            free(object.file_bytes);
        free(object.sections);
        free(object.output_sections);
        free(object.section_offsets);
        free(object.global_ids);
    }
    for (uint8_t *bytes :
         common::vspan(ctx->archive_bytes.data(), ctx->archive_count))
        free(bytes);
    free(ctx->objects);
    free(ctx->output_sections);
    free(ctx->globals);
    common::string_index_free(&ctx->global_index);
    free(ctx->fixups);
    free(ctx->imports);
    free(ctx->got_globals);
    free(ctx->stub_globals);
    free(ctx);
}

static uint32_t macho_section_index_find(uint32_t osi, const uint32_t *order,
                                         uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (order[i] == osi)
            return i + 1;
    return 0;
}

/* one link; the state is the link's own (struct macho_context), so several can run at once; only the libSystem export table is shared (macho_libsystem_load) */
static int macho_link_finish(MachoContext *ctx, const char **inputs, int status)
{
    free(inputs);
    macho_context_destroy(ctx);
    return status;
}

/* ---------------- archives ---------------- */

constexpr size_t MachoArchiveMembersMax = 256;

/* the whole file at path into the context's memory; false (with the error reported) when it cannot be read */
static bool macho_file_load(MachoContext *ctx, port::Dir dirfd,
                            const char *path, uint8_t **bytes, size_t *size)
{
    int fd = port::file_open_read_at(dirfd, path);
    port::FileStat st{};
    if (fd < 0 || port::file_stat(fd, &st)) {
        macho_error_report(ctx, "cannot open %s: %s", path, strerror(errno));
        if (fd >= 0)
            port::file_close(fd);
        return false;
    }
    *size = static_cast<size_t>(st.st_size);
    *bytes = static_cast<uint8_t *>(macho_alloc(ctx, *size + 8));
    size_t got = 0;
    while (got < *size) {
        ptrdiff_t r = port::file_read_bytes(fd, *bytes + got, *size - got);
        if (r <= 0)
            break;
        got += static_cast<size_t>(r);
    }
    port::file_close(fd);
    return got == *size;
}

static bool macho_symbol_is_external_definition(const MachoNlist *n)
{
    return (n->type & 0x01) && (n->type & 0x0e) == 0x0e; /* N_EXT, N_SECT */
}

/* whether member m defines a name some loaded object references and no loaded object defines */
static bool macho_member_needed(MachoContext *ctx, const MachoObject *m)
{
    for (uint32_t i = 0; i < m->symbol_count; i++) {
        if (!macho_symbol_is_external_definition(&m->symbols[i]))
            continue;
        const char *name = macho_object_symbol_name(m, i);
        bool referenced = false, defined = false;
        for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
            const MachoObject *o = &ctx->objects[oi];
            for (uint32_t k = 0; k < o->symbol_count; k++) {
                const MachoNlist *n = &o->symbols[k];
                if (!(n->type & 0x01) ||
                    strcmp(macho_object_symbol_name(o, k), name))
                    continue;
                if ((n->type & 0x0e) == 0x0e)
                    defined = true;
                else if (!(n->type & 0x0e))
                    referenced = true;
            }
        }
        /* (libSystem's own definition wins, as in ld) */
        if (referenced && !defined &&
            !(macho_libsystem_load(ctx) && macho_libsystem_is_exported(name)))
            return true;
    }
    return false;
}

/* the members of an archive that resolve references, as an ar archive does for ld: repeated until no member is wanted */
static void macho_archive_load(MachoContext *ctx, const char *path,
                               const uint8_t *bytes, size_t size)
{
    uint32_t count = 0, files = 0;
    common::ArchiveCursor cursor{};
    if (ctx->archive_count < 8)
        ctx->archive_bytes[ctx->archive_count++] = const_cast<uint8_t *>(bytes);
    common::ArchiveMember m{};

    common::archive_cursor_init(&cursor, bytes, size);
    cursor.offset = common::VarchiveMagicSize;
    while (common::archive_member_next(&cursor, &m)) {
        common::archive_cursor_advance(&cursor, &m);
        files++;
    }
    auto *member = static_cast<MachoObject *>(
        macho_alloc(ctx, (files + size_t{1}) * sizeof(MachoObject)));
    bool *taken = static_cast<bool *>(
        macho_alloc(ctx, (files + size_t{1}) * sizeof(bool)));

    common::archive_cursor_init(&cursor, bytes, size);
    cursor.offset = common::VarchiveMagicSize;
    while (common::archive_member_next(&cursor, &m)) {
        common::archive_cursor_advance(&cursor, &m);
        if (m.kind != common::VarchiveMemberFile || !m.data_fits)
            continue;
        MachoObject *o = &member[count];
        o->path = path;
        o->file_bytes = const_cast<uint8_t *>(m.data);
        o->size = static_cast<size_t>(m.size);
        o->borrowed = true;
        if (!macho_object_read(ctx, o))
            continue;
        count++;
    }
    bool full = false;
    for (bool progress = true; progress && !full;) {
        progress = false;
        for (uint32_t i = 0; i < count; i++) {
            if (taken[i] || !macho_member_needed(ctx, &member[i]))
                continue;
            if (ctx->object_count >= ctx->object_capacity) {
                macho_error_report(ctx, "%s: too many archive members", path);
                full = true; /* (the members not taken are freed below) */
                break;
            }
            taken[i] = true;
            progress = true;
            ctx->objects[ctx->object_count++] = member[i];
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        if (taken[i])
            continue;
        free(member[i].sections);
        free(member[i].output_sections);
        free(member[i].section_offsets);
        free(member[i].global_ids);
    }
    free(member);
    free(taken);
}

/* libvcc.a beside the running tool: the helpers libSystem lacks, linked into every program */
static const char *macho_runtime_archive(MachoContext *ctx)
{
    std::array<char, 4096> self = {};
    if (port::process_executable(self.data(), self.size()) <= 0)
        return nullptr;
    char *slash = strrchr(self.data(), '/');
    if (!slash)
        return nullptr;
    *slash = 0;
    size_t n = strlen(self.data()) + 16;
    char *path = static_cast<char *>(macho_alloc(ctx, n));
    snprintf(path, n, "%s/libvcc.a", self.data());
    if (access(path, R_OK))
        return nullptr;
    return path;
}

int macho_link(int argc, char **argv, port::Dir dirfd, FILE *err)
{
    auto *ctx = static_cast<MachoContext *>(calloc(1, sizeof(MachoContext)));
    if (!ctx) {
        fputs("vld: out of memory\n", err ? err : stderr);
        return 1;
    }
    ctx->diagnostics.reset(err, "vld", 20);
    ctx->text_section = ctx->stubs_section = ctx->got_section = MACHO_NONE;
    const char *out = "a.out";
    const char **inputs = static_cast<const char **>(
        macho_alloc(ctx, static_cast<size_t>(argc) * sizeof(char *)));
    uint32_t ninputs = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc) {
            out = argv[++i];
            continue;
        }
        if (!strncmp(a, "-l", 2)) {
            const char *l = a + 2;
            if (strcmp(l, "c") && strcmp(l, "m") && strcmp(l, "pthread") &&
                strcmp(l, "dl") && strcmp(l, "System"))
                macho_error_report(
                    ctx, "library -l%s is not supported (only libSystem)", l);
            continue;
        }
        if (!strcmp(a, "-arch") && i + 1 < argc) {
            if (strcmp(argv[++i], "arm64"))
                macho_error_report(ctx, "-arch %s is not supported", argv[i]);
            continue;
        }
        if (!strncmp(a, "-L", 2)) {
            if (!a[2])
                i++;
            continue;
        }
        if (!strcmp(a, "--vroom-stubs"))
            continue;
        if (!strcmp(a, "-dead_strip") || !strcmp(a, "-no_dead_strip") ||
            !strcmp(a, "-pie") || !strcmp(a, "-dynamic") ||
            !strcmp(a, "-execute") || !strcmp(a, "-demangle"))
            continue;
        if (!strcmp(a, "-platform_version") && i + 3 < argc) {
            i += 3;
            continue;
        }
        if (!strcmp(a, "-syslibroot") && i + 1 < argc) {
            i++;
            continue;
        }
        if (a[0] == '-' && a[1]) {
            macho_error_report(ctx, "unknown argument: %s", a);
            continue;
        }
        inputs[ninputs++] = a;
    }
    if (!ninputs)
        macho_error_report(ctx, "no input files");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, inputs, 1);

    /* read inputs: objects first, then archives (and libvcc.a) for what they leave undefined */
    const char *runtime = macho_runtime_archive(ctx);
    ctx->object_capacity = ninputs + MachoArchiveMembersMax;
    ctx->objects = static_cast<MachoObject *>(
        macho_alloc(ctx, ctx->object_capacity * sizeof(MachoObject)));
    const char **archives = static_cast<const char **>(
        macho_alloc(ctx, (ninputs + 1) * sizeof(char *)));
    uint32_t narchives = 0;
    for (const auto *input : common::vspan(inputs, ninputs)) {
        MachoObject *o = &ctx->objects[ctx->object_count];
        o->path = input;
        if (!macho_file_load(ctx, dirfd, input, &o->file_bytes, &o->size)) {
            macho_error_report(ctx, "%s: cannot read", input);
            continue;
        }
        if (common::archive_format_detect(o->file_bytes, o->size) !=
            common::VarchiveFormatNone) {
            archives[narchives++] = input;
            continue;
        }
        ctx->object_count++;
        if (!macho_object_read(ctx, o))
            macho_error_report(ctx, "%s: cannot read", input);
    }
    if (runtime)
        archives[narchives++] = runtime;
    for (const char *archive : common::vspan(archives, narchives)) {
        uint8_t *bytes = nullptr;
        size_t size = 0;
        if (std::atomic_load(&ctx->diagnostics.error_count))
            break;
        if (!macho_file_load(ctx, dirfd, archive, &bytes, &size))
            macho_error_report(ctx, "%s: cannot read", archive);
        else
            macho_archive_load(ctx, archive, bytes, size);
    }
    free(archives);
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, inputs, 1);

    /* output sections: __text and __stubs first in __TEXT, __got alone in __DATA_CONST */
    ctx->text_section = macho_output_section_get(ctx, "__TEXT", "__text",
                                                 ld::SAttrPureInstructions |
                                                     ld::SAttrSomeInstructions);
    ctx->stubs_section =
        macho_output_section_get(ctx, "__TEXT", "__stubs",
                                 ld::SSymbolStubs | ld::SAttrPureInstructions |
                                     ld::SAttrSomeInstructions);
    ctx->output_sections[ctx->stubs_section].align = 4;
    ctx->got_section = macho_output_section_get(ctx, "__DATA_CONST", "__got",
                                                ld::SNonLazySymbolPointers);
    ctx->output_sections[ctx->got_section].align = 8;
    uint32_t minos = 0;
    for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
        MachoObject *o = &ctx->objects[oi];
        common::keep_max(minos, o->minimum_os_version);
        o->output_sections = static_cast<uint32_t *>(
            macho_alloc(ctx, (o->section_count + 1) * sizeof(uint32_t)));
        o->section_offsets = static_cast<uint64_t *>(
            macho_alloc(ctx, (o->section_count + 1) * sizeof(uint64_t)));
        for (uint32_t s = 0; s < o->section_count; s++) {
            MachoSectionHeader *x = &o->sections[s];
            o->output_sections[s] = MACHO_NONE;
            if ((x->flags & 0xff) == ld::SThreadLocalVariables)
                ctx->has_tlv = true;
            if ((x->flags & ld::SAttrDebug) ||
                !strncmp(x->segment_name, "__LD", 16) ||
                !strncmp(x->segment_name, "__DWARF", 16))
                continue;
            if (strncmp(x->segment_name, "__TEXT", 16) &&
                strncmp(x->segment_name, "__DATA", 16)) {
                macho_error_report(ctx,
                                   "%s: section %.16s,%.16s is not supported",
                                   o->path, x->segment_name, x->section_name);
                continue;
            }
            uint32_t osi = macho_output_section_get(ctx, x->segment_name,
                                                    x->section_name, x->flags);
            MachoOutputSection *os = &ctx->output_sections[osi];
            uint32_t al = 0;
            if (x->align < 16) {
                al = 1u << x->align;
            } else {
                al = 1u << 15;
            }
            common::keep_max(os->align, al);
            os->size = macho_value_align_up(os->size, al);
            o->output_sections[s] = osi;
            o->section_offsets[s] = os->size;
            os->size += x->size;
        }
    }

    /* symbols */
    for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
        MachoObject *o = &ctx->objects[oi];
        o->global_ids = static_cast<uint32_t *>(
            macho_alloc(ctx, (o->symbol_count + 1) * sizeof(uint32_t)));
        for (uint32_t i = 0; i < o->symbol_count; i++) {
            const MachoNlist *n = &o->symbols[i];
            o->global_ids[i] = MACHO_NONE;
            if ((n->type & ld::NStab) || !(n->type & ld::NExt))
                continue;
            uint32_t g = macho_global_find_or_add(
                ctx, macho_object_symbol_name(o, i), true);
            o->global_ids[i] = g;
            MachoGlobalSymbol *x = &ctx->globals[g];
            uint8_t ty = n->type & ld::NType;
            if (ty == ld::NUndf && n->value) { /* common */
                if (x->object == MACHO_NONE) {
                    x->common = true;
                    common::keep_max(x->common_size, n->value);
                    uint32_t al = 1u << ((n->description >> 8) & 0xf);
                    common::keep_max(x->common_alignment, al);
                }
                continue;
            }
            if (ty == ld::NUndf) {
                if (x->first_reference_object == MACHO_NONE)
                    x->first_reference_object = oi;
                if (!(n->description & ld::NWeakRef))
                    x->strong_reference = true;
                continue;
            }
            bool weak = n->description & ld::NWeakDef;
            if (x->object != MACHO_NONE) {
                if (x->weak && !weak) {
                    x->object = oi, x->symbol = i, x->weak = false;
                } else if (!weak && !x->weak) {
                    macho_error_report(ctx,
                                       "duplicate symbol: %s\n>>> defined in "
                                       "%s\n>>> defined in %s",
                                       x->name, ctx->objects[x->object].path,
                                       o->path);
                }
                continue;
            }
            x->object = oi;
            x->symbol = i;
            x->weak = weak;
            x->common = false;
        }
    }
    /* commons into __DATA,__common */
    for (uint32_t g = 0; g < ctx->global_count; g++)
        if (ctx->globals[g].common && ctx->globals[g].object == MACHO_NONE) {
            uint32_t osi = macho_output_section_get(ctx, "__DATA", "__common",
                                                    ld::SZerofill);
            MachoOutputSection *os = &ctx->output_sections[osi];
            uint32_t al = 0;
            if (ctx->globals[g].common_alignment) {
                al = ctx->globals[g].common_alignment;
            } else {
                al = 1;
            }
            common::keep_max(os->align, al);
            os->size = macho_value_align_up(os->size, al);
            ctx->globals[g].address = os->size; /* offset until layout */
            os->size += ctx->globals[g].common_size;
        }
    /* undefined -> imports from libSystem */
    bool need_sys = false;
    for (const auto &global : common::vspan(ctx->globals, ctx->global_count))
        if (global.object == MACHO_NONE && !global.common)
            need_sys = true;
    if (need_sys && !macho_libsystem_load(ctx))
        return macho_link_finish(ctx, inputs, 1);
    if (!macho_sdk_version)
        macho_libsystem_load(ctx);
    for (uint32_t g = 0; g < ctx->global_count; g++) {
        MachoGlobalSymbol *x = &ctx->globals[g];
        if (x->object != MACHO_NONE || x->common)
            continue;
        /* a weak reference to a symbol nothing defines (the _ZTH of an
           extern thread_local) binds as a weak import: null at run time */
        if (!macho_libsystem_is_exported(x->name) && !x->strong_reference) {
            macho_import_index(ctx, g);
            continue;
        }
        if (!macho_libsystem_is_exported(x->name)) {
            const char *selected = nullptr;
            if (x->first_reference_object != MACHO_NONE) {
                selected = ctx->objects[x->first_reference_object].path;
            } else {
                selected = "?";
            }
            macho_error_report(ctx,
                               "undefined symbol: %s\n>>> referenced by %s",
                               x->name, selected);
            continue;
        }
        macho_import_index(ctx, g);
    }
    uint32_t gmain = macho_global_find_or_add(ctx, "_main", false);
    if (gmain == MACHO_NONE || ctx->globals[gmain].object == MACHO_NONE)
        macho_error_report(ctx, "undefined symbol: _main");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, inputs, 1);

    /* scan relocations: stubs, GOT slots, pointer fixups (addresses come later) */
    /* (pass 0 needs no addresses except for fixups, which are redone after layout) */
    macho_relocations_process(ctx, 0, nullptr);
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, inputs, 1);
    ctx->output_sections[ctx->stubs_section].size = 12ull * ctx->stub_count;
    ctx->output_sections[ctx->got_section].size = 8ull * ctx->got_count;

    /* output order: per segment, __text/__stubs first, zerofill last */
    uint32_t *order = static_cast<uint32_t *>(macho_alloc(
                 ctx, (ctx->output_section_count + 1) * sizeof(uint32_t))),
             nord = 0;
    /* __thread_data ends the file-backed sections and __thread_bss starts the
     * zerofill ones, so the two are adjacent: the TLV template is one range */
    for (int seg = 0; seg < ld::SegLinkedit; seg++)
        for (int zf = 0; zf < 2; zf++)
            for (int tls_pass = 0; tls_pass < 2; tls_pass++)
                for (uint32_t i = 0; i < ctx->output_section_count; i++) {
                    const MachoOutputSection &os = ctx->output_sections[i];
                    uint32_t type = os.flags & 0xff;
                    bool tls = type == ld::SThreadLocalRegular ||
                               type == ld::SThreadLocalZerofill;
                    /* zerofill: the TLS section first; else it goes last */
                    int tls_at = 1;
                    if (zf == 1)
                        tls_at = 0;
                    if (os.segment_index == seg && os.zerofill == (zf != 0) &&
                        os.size && tls == (tls_pass == tls_at))
                        order[nord++] = i;
                }

    /* load commands: sizes first */
    const char *dylinker = "/usr/lib/dyld",
               *libsys = "/usr/lib/libSystem.B.dylib";
    std::array<uint32_t, ld::MachoSegmentCount> nsegsecs = {0};
    for (auto entry : common::vspan(order, nord))
        nsegsecs[static_cast<size_t>(
            ctx->output_sections[entry].segment_index)]++;
    std::array<bool, ld::MachoSegmentCount> segpresent = {
        true, nsegsecs[ld::SegDataConst] > 0, nsegsecs[ld::SegData] > 0, true};
    uint32_t nsegs = 1; /* __PAGEZERO */
    uint32_t sizeofcmds = 72;
    for (int s = 0; s < ld::MachoSegmentCount; s++)
        if (segpresent[static_cast<size_t>(s)]) {
            nsegs++;
            sizeofcmds += 72 + 80 * nsegsecs[static_cast<size_t>(s)];
        }
    auto dylinker_sz = static_cast<uint32_t>(
        macho_value_align_up(12 + strlen(dylinker) + 1, 8));
    auto libsys_sz =
        static_cast<uint32_t>(macho_value_align_up(24 + strlen(libsys) + 1, 8));
    sizeofcmds +=
        16 + 16 + 24 + 80 + dylinker_sz + 24 + 24 + 16 + 24 + libsys_sz + 16;
    /* chained fixups, exports trie, symtab, dysymtab, dylinker, uuid, build version,
	 * source version, main, load dylib, code signature */
    uint32_t ncmds = nsegs + 11;

    /* layout */
    uint64_t addr = MACHO_IMAGE_BASE + 32 + sizeofcmds,
             segstart[ld::MachoSegmentCount], segend[ld::MachoSegmentCount],
             segfile[ld::MachoSegmentCount], segfilesz[ld::MachoSegmentCount];
    uint64_t fileoff = 0;
    segstart[ld::SegText] = MACHO_IMAGE_BASE;
    segfile[ld::SegText] = 0;
    for (int seg = 0; seg < ld::SegLinkedit; seg++) {
        if (seg > ld::SegText) {
            segstart[seg] = addr = macho_value_align_up(addr, MACHO_PAGE_SIZE);
            segfile[seg] = fileoff =
                macho_value_align_up(fileoff, MACHO_PAGE_SIZE);
        }
        uint64_t fend = segstart[seg];
        for (auto entry : common::vspan(order, nord)) {
            MachoOutputSection *os = &ctx->output_sections[entry];
            if (os->segment_index != seg)
                continue;
            addr = macho_value_align_up(addr, os->align);
            os->address = addr;
            if (os->zerofill) {
                os->file_offset = 0;
            } else {
                os->file_offset = segfile[seg] + (addr - segstart[seg]);
            }
            addr += os->size;
            if (!os->zerofill)
                fend = addr;
        }
        segend[seg] = macho_value_align_up(addr, MACHO_PAGE_SIZE);
        if (seg == ld::SegText) {
            segend[seg] = macho_value_align_up(addr, MACHO_PAGE_SIZE);
            segfilesz[seg] = segend[seg] - segstart[seg];
        } else {
            if (segpresent[static_cast<size_t>(seg)] &&
                fend > segstart[static_cast<size_t>(seg)]) {
                segfilesz[seg] =
                    macho_value_align_up(fend - segstart[seg], MACHO_PAGE_SIZE);
            } else {
                segfilesz[seg] = 0;
            }
        }
        if (seg == ld::SegText)
            fileoff = segfilesz[seg];
        else if (!segfilesz[seg])
            segfile[seg] =
                0; /* no bytes in the file: the next segment starts where this one would have */
        else
            fileoff = segfile[seg] + segfilesz[seg];
        if (!segpresent[static_cast<size_t>(seg)]) {
            segend[seg] = segstart[seg];
            addr = segstart[seg];
        }
    }
    segstart[ld::SegLinkedit] = macho_value_align_up(addr, MACHO_PAGE_SIZE);
    segfile[ld::SegLinkedit] = macho_value_align_up(fileoff, MACHO_PAGE_SIZE);

    if (ctx->has_tlv) {
        ctx->tlv_template_base = UINT64_MAX;
        for (auto &os :
             common::vspan(ctx->output_sections, ctx->output_section_count)) {
            uint32_t t = os.flags & 0xff;
            if (!os.size)
                continue; /* an empty section keeps address 0 */
            if (t != ld::SThreadLocalRegular && t != ld::SThreadLocalZerofill)
                continue;
            ctx->tlv_template_base =
                std::min(ctx->tlv_template_base, os.address);
            ctx->tlv_template_end =
                std::max(ctx->tlv_template_end, os.address + os.size);
        }
    }

    /* final symbol addresses */
    for (uint32_t g = 0; g < ctx->global_count; g++) {
        MachoGlobalSymbol *x = &ctx->globals[g];
        if (x->object != MACHO_NONE)
            x->address = macho_local_symbol_address(
                ctx, &ctx->objects[x->object], x->symbol);
        else if (x->common)
            x->address += ctx
                              ->output_sections[macho_output_section_get(
                                  ctx, "__DATA", "__common", ld::SZerofill)]
                              .address;
    }
    /* fixups again, now with addresses: GOT slots and data pointers */
    ctx->fixup_count = 0;
    {
        uint32_t keep_ngot = ctx->got_count, keep_nstub = ctx->stub_count;
        macho_relocations_process(
            ctx, 0,
            nullptr); /* slots are idempotent; fixups recorded with final addresses */
        if (ctx->got_count != keep_ngot || ctx->stub_count != keep_nstub)
            macho_error_report(ctx, "internal: slot count changed");
    }
    for (uint32_t k = 0; k < ctx->got_count; k++) {
        uint32_t g = ctx->got_globals[k];
        uint64_t at = ctx->output_sections[ctx->got_section].address + 8ull * k;
        if (ctx->globals[g].import_index != MACHO_NONE)
            macho_fixup_add(ctx, at, 1ull << 63 | ctx->globals[g].import_index);
        else
            macho_fixup_add(ctx, at, ctx->globals[g].address);
    }
    std::sort(ctx->fixups, ctx->fixups + ctx->fixup_count,
              [](const MachoFixup &x, const MachoFixup &y) {
                  return x.address < y.address;
              });
    for (uint32_t k = 0; k < ctx->fixup_count; k++) {
        if (ctx->fixups[k].address & 7)
            macho_error_report(
                ctx, "pointer fixup at 0x%llx is not 8-byte aligned",
                static_cast<unsigned long long>(ctx->fixups[k].address));
        if (!(ctx->fixups[k].value >> 63) &&
            (ctx->fixups[k].value < MACHO_IMAGE_BASE ||
             ctx->fixups[k].value - MACHO_IMAGE_BASE >= (1ull << 36)))
            macho_error_report(
                ctx, "pointer fixup target 0x%llx out of range",
                static_cast<unsigned long long>(ctx->fixups[k].value));
    }
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, inputs, 1);

    /* ---- __LINKEDIT ---- */
    MachoBuffer le = {.bytes = nullptr};
    /* chained fixups */
    uint64_t cf_off = 0;
    {
        MachoBuffer cf = {.bytes = nullptr};
        uint32_t segidx[ld::MachoSegmentCount +
                        1]; /* LC_SEGMENT ordinal of each of our segments */
        uint32_t si = 1;
        for (int s = 0; s < ld::MachoSegmentCount; s++) {
            if (segpresent[static_cast<size_t>(s)]) {
                segidx[s] = si++;
            } else {
                segidx[s] = MACHO_NONE;
            }
        }
        /* header (28 bytes), padded to 32 */
        for (int i = 0; i < 8; i++)
            macho_buffer_append_u32(ctx, &cf, 0);
        auto starts_off = static_cast<uint32_t>(cf.length);
        uint32_t seg_count = nsegs;
        macho_buffer_append_u32(ctx, &cf, seg_count);
        size_t seginfo_at = cf.length;
        for (uint32_t i = 0; i < seg_count; i++)
            macho_buffer_append_u32(ctx, &cf, 0);
        for (int s = ld::SegDataConst; s <= ld::SegData; s++) {
            if (!segpresent[static_cast<size_t>(s)])
                continue;
            uint64_t lo = segstart[s], hi = segend[s];
            uint32_t first = 0;
            while (first < ctx->fixup_count && ctx->fixups[first].address < lo)
                first++;
            if (first == ctx->fixup_count || ctx->fixups[first].address >= hi)
                continue;
            macho_buffer_pad(ctx, &cf, 4);
            uint32_t info_off = static_cast<uint32_t>(cf.length) - starts_off;
            memcpy(cf.bytes + seginfo_at + 4 * segidx[s], &info_off, 4);
            auto pages = static_cast<uint16_t>((hi - lo) / MACHO_PAGE_SIZE);
            uint32_t sz = 22 + 2 * pages;
            macho_buffer_append_u32(ctx, &cf, sz);
            macho_buffer_append_u16(ctx, &cf,
                                    static_cast<uint16_t>(MACHO_PAGE_SIZE));
            macho_buffer_append_u16(ctx, &cf,
                                    6); /* DYLD_CHAINED_PTR_64_OFFSET */
            macho_buffer_append_u64(ctx, &cf, lo - MACHO_IMAGE_BASE);
            macho_buffer_append_u32(ctx, &cf, 0);
            macho_buffer_append_u16(ctx, &cf, pages);
            for (uint16_t p = 0; p < pages; p++) {
                uint16_t st = 0xffff;
                for (uint32_t k = first;
                     k < ctx->fixup_count && ctx->fixups[k].address < hi; k++)
                    if ((ctx->fixups[k].address - lo) / MACHO_PAGE_SIZE == p) {
                        st = static_cast<uint16_t>(
                            (ctx->fixups[k].address - lo) % MACHO_PAGE_SIZE);
                        break;
                    }
                macho_buffer_append_u16(ctx, &cf, st);
            }
        }
        macho_buffer_pad(ctx, &cf, 4);
        auto imports_off = static_cast<uint32_t>(cf.length);
        MachoBuffer names = {.bytes = nullptr};
        macho_buffer_append(ctx, &names, "", 1);
        for (uint32_t i = 0; i < ctx->import_count; i++) {
            auto no = static_cast<uint32_t>(names.length);
            macho_buffer_append(ctx, &names, ctx->globals[ctx->imports[i]].name,
                                strlen(ctx->globals[ctx->imports[i]].name) + 1);
            const MachoGlobalSymbol &import = ctx->globals[ctx->imports[i]];
            uint32_t weak_import = 0;
            if (!import.strong_reference &&
                !macho_libsystem_is_exported(import.name))
                weak_import = 1u << 8;
            macho_buffer_append_u32(
                ctx, &cf,
                1u | weak_import | no << 9); /* lib ordinal 1 (libSystem) */
        }
        auto symbols_off = static_cast<uint32_t>(cf.length);
        macho_buffer_append(ctx, &cf, names.bytes, names.length);
        free(names.bytes);
        macho_buffer_pad(ctx, &cf, 8);
        std::array<uint32_t, 7> hdr = {
            0, starts_off, imports_off, symbols_off, ctx->import_count, 1, 0};
        memcpy(cf.bytes, hdr.data(), sizeof hdr);
        cf_off = le.length;
        macho_buffer_append(ctx, &le, cf.bytes, cf.length);
        free(cf.bytes);
    }
    uint64_t cf_size = le.length - cf_off;
    /* exports trie: __mh_execute_header at offset 0 */
    uint64_t ex_off = le.length;
    {
        static constexpr char nm[] = "__mh_execute_header";
        std::array<uint8_t, 2 + sizeof nm + 1> root{};
        root[0] = 0;
        root[1] = 1;
        memcpy(root.data() + 2, nm, sizeof nm);
        root[2 + sizeof nm] = static_cast<uint8_t>(
            2 + sizeof nm + 1); /* child offset (uleb, < 128) */
        macho_buffer_append(ctx, &le, root.data(), sizeof root);
        std::array<uint8_t, 4> child = {
            2, 0, 0, 0}; /* terminal: flags 0, address 0; no children */
        macho_buffer_append(ctx, &le, child.data(), sizeof child);
        macho_buffer_pad(ctx, &le, 8);
    }
    uint64_t ex_size = le.length - ex_off;

    /* symbol table: locals, external definitions, imports */
    auto *syms = static_cast<MachoOutputSymbol *>(macho_alloc(
        ctx, (ctx->global_count + 1 + 64) * sizeof(MachoOutputSymbol)));
    uint32_t nsyms = 0, nlocal = 0, nextdef = 0, nundef = 0;
    uint32_t *sorted = static_cast<uint32_t *>(
                 macho_alloc(ctx, (ctx->global_count + 1) * sizeof(uint32_t))),
             ns = 0;
    for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
        MachoObject *o = &ctx->objects[oi];
        for (uint32_t i = 0; i < o->symbol_count; i++) {
            const MachoNlist *n = &o->symbols[i];
            if ((n->type & ld::NStab) || (n->type & ld::NExt) ||
                (n->type & ld::NType) != ld::NSect)
                continue;
            const char *nm = macho_object_symbol_name(o, i);
            if (nm[0] == 'l' || nm[0] == 'L' || !nm[0])
                continue;
            uint32_t s = n->section_number - 1u;
            if (s >= o->section_count || o->output_sections[s] == MACHO_NONE)
                continue;
            syms = static_cast<MachoOutputSymbol *>(
                realloc(syms, (nsyms + ctx->global_count + 2) *
                                  sizeof(MachoOutputSymbol)));
            syms[nsyms++] =
                VCC_LITERAL(MachoOutputSymbol, nm,
                            macho_local_symbol_address(ctx, o, i), ld::NSect,
                            (uint8_t)macho_section_index_find(
                                o->output_sections[s], order, nord),
                            0);
            nlocal++;
        }
    }
    syms = static_cast<MachoOutputSymbol *>(realloc(
        syms, (nsyms + ctx->global_count + 2) * sizeof(MachoOutputSymbol)));
    syms[nsyms++] =
        VCC_LITERAL(MachoOutputSymbol, "__mh_execute_header", MACHO_IMAGE_BASE,
                    ld::NSect | ld::NExt, 1, 0x10);
    nextdef++;
    for (uint32_t g = 0; g < ctx->global_count; g++)
        if (ctx->globals[g].object != MACHO_NONE || ctx->globals[g].common)
            sorted[ns++] = g;
    macho_global_ids_sort_by_name(ctx, sorted, ns);
    for (auto entry : common::vspan(sorted, ns)) {
        MachoGlobalSymbol *x = &ctx->globals[entry];
        uint32_t osi = MACHO_NONE;
        if (x->object != MACHO_NONE) {
            const MachoObject *o = &ctx->objects[x->object];
            const MachoNlist *n = &o->symbols[x->symbol];
            if ((n->type & ld::NType) == ld::NSect &&
                n->section_number - 1u < o->section_count)
                osi = o->output_sections[n->section_number - 1u];
        } else {
            osi = macho_output_section_get(ctx, "__DATA", "__common",
                                           ld::SZerofill);
        }
        syms[nsyms++] = VCC_LITERAL(
            MachoOutputSymbol, x->name, x->address, ld::NSect | ld::NExt,
            (uint8_t)(osi == MACHO_NONE
                          ? 0
                          : macho_section_index_find(osi, order, nord)),
            0);
        nextdef++;
    }
    /* "__mh_execute_header" sorts before user names in strcmp order only by chance: keep ld64's sort */
    {
        MachoOutputSymbol *e = syms + nlocal;
        for (uint32_t a = 1; a < nextdef; a++) {
            MachoOutputSymbol t = e[a];
            uint32_t b = a;
            while (b > 0 && strcmp(e[b - 1].name, t.name) > 0) {
                e[b] = e[b - 1];
                b--;
            }
            e[b] = t;
        }
    }
    ns = 0;
    for (auto import : common::vspan(ctx->imports, ctx->import_count))
        sorted[ns++] = import;
    macho_global_ids_sort_by_name(ctx, sorted, ns);
    uint32_t undef0 = nsyms;
    for (uint32_t k = 0; k < ns; k++) {
        syms[nsyms++] =
            VCC_LITERAL(MachoOutputSymbol, ctx->globals[sorted[k]].name, 0,
                        ld::NUndf | ld::NExt, 0, 1u << 8);
        ctx->globals[sorted[k]].common_alignment =
            nsyms - 1; /* reused: symbol index of the import */
        nundef++;
    }
    (void)undef0;
    MachoBuffer strt = {.bytes = nullptr};
    macho_buffer_append(ctx, &strt, " ", 2);
    macho_buffer_pad(ctx, &le, 8);
    uint64_t sym_off = le.length;
    for (const auto &sym : common::vspan(syms, nsyms)) {
        MachoNlist n = {.string_index = static_cast<uint32_t>(strt.length),
                        .type = sym.type,
                        .section_number = sym.section,
                        .description = sym.description,
                        .value = sym.address};
        macho_buffer_append(ctx, &strt, sym.name, strlen(sym.name) + 1);
        macho_buffer_append(ctx, &le, &n, sizeof n);
    }
    /* indirect symbols: __stubs then __got */
    uint64_t ind_off = le.length;
    for (uint32_t k = 0; k < ctx->stub_count; k++)
        macho_buffer_append_u32(
            ctx, &le, ctx->globals[ctx->stub_globals[k]].common_alignment);
    for (uint32_t k = 0; k < ctx->got_count; k++)
        macho_buffer_append_u32(
            ctx, &le,
            ctx->globals[ctx->got_globals[k]].import_index != MACHO_NONE
                ? ctx->globals[ctx->got_globals[k]].common_alignment
                : 0x80000000u);
    uint32_t nind = ctx->stub_count + ctx->got_count;
    macho_buffer_pad(ctx, &le, 8); /* dyld wants the string pool 8-aligned */
    uint64_t str_off = le.length;
    macho_buffer_pad(ctx, &strt, 8);
    macho_buffer_append(ctx, &le, strt.bytes, strt.length);
    free(strt.bytes);
    uint64_t str_size = le.length - str_off;
    macho_buffer_pad(ctx, &le, 16);
    uint64_t sig_off = le.length;

    /* code signature size */
    const char *ident = nullptr;
    if (strrchr(out, '/')) {
        ident = strrchr(out, '/') + 1;
    } else {
        ident = out;
    }
    uint64_t code_limit = segfile[ld::SegLinkedit] + sig_off;
    auto nslots = static_cast<uint32_t>((code_limit + 4095) / 4096);
    uint32_t cd_size =
        88 + static_cast<uint32_t>(strlen(ident)) + 1 + 32 * nslots;
    uint32_t sig_size = 20 + cd_size;
    uint64_t le_size = sig_off + sig_size;
    uint64_t filesize = segfile[ld::SegLinkedit] + le_size;

    /* ---- the image ---- */
    auto *img = static_cast<uint8_t *>(macho_alloc(ctx, filesize));
    MachoBuffer lc = {.bytes = nullptr};
    uint32_t header_flags = 0x1 | 0x4 | 0x80 | 0x200000;
    if (ctx->has_tlv)
        header_flags |= 0x800000u;
    {
        std::array<uint32_t, 8> mh = {
            static_cast<uint32_t>(ld::MhMagic64),
            ld::CpuArm64,
            0,
            ld::MhExecute,
            ncmds,
            sizeofcmds,
            header_flags,
            0}; /* NOUNDEFS DYLDLINK TWOLEVEL PIE (TLV: MH_HAS_TLV_DESCRIPTORS,
                   or dyld never registers the image's TLV template) */
        macho_buffer_append(ctx, &lc, mh.data(), sizeof mh);
    }
#define MACHO_SEGMENT_COMMAND_WRITE(name, vmaddr, vmsize, fo, fs, maxp, initp, \
                                    nsec, fl)                                  \
    do {                                                                       \
        char sn[16] = {0};                                                     \
        strncpy(sn, name, 16);                                                 \
        macho_buffer_append_u32(ctx, &lc, ld::LcSegment64);                    \
        macho_buffer_append_u32(ctx, &lc, 72 + 80 * (nsec));                   \
        macho_buffer_append(ctx, &lc, sn, 16);                                 \
        macho_buffer_append_u64(ctx, &lc, vmaddr);                             \
        macho_buffer_append_u64(ctx, &lc, vmsize);                             \
        macho_buffer_append_u64(ctx, &lc, fo);                                 \
        macho_buffer_append_u64(ctx, &lc, fs);                                 \
        macho_buffer_append_u32(ctx, &lc, maxp);                               \
        macho_buffer_append_u32(ctx, &lc, initp);                              \
        macho_buffer_append_u32(ctx, &lc, nsec);                               \
        macho_buffer_append_u32(ctx, &lc, fl);                                 \
    } while (0)
    MACHO_SEGMENT_COMMAND_WRITE("__PAGEZERO", 0, MACHO_IMAGE_BASE, 0, 0, 0, 0,
                                0, 0);
    static std::array<const char *, ld::MachoSegmentCount> segnames = {
        "__TEXT", "__DATA_CONST", "__DATA", "__LINKEDIT"};
    for (int s = 0; s < ld::SegLinkedit; s++) {
        if (!segpresent[static_cast<size_t>(s)])
            continue;
        uint32_t prot = 0;
        if (s == ld::SegText) {
            prot = 5;
        } else {
            prot = 3;
        }
        MACHO_SEGMENT_COMMAND_WRITE(segnames[static_cast<size_t>(s)],
                                    segstart[static_cast<size_t>(s)],
                                    segend[s] - segstart[s], segfile[s],
                                    segfilesz[static_cast<size_t>(s)], prot,
                                    prot, nsegsecs[static_cast<size_t>(s)],
                                    s == ld::SegDataConst ? 0x10u : 0u);
        for (auto entry : common::vspan(order, nord)) {
            MachoOutputSection *os = &ctx->output_sections[entry];
            if (os->segment_index != s)
                continue;
            macho_buffer_append(ctx, &lc, os->name, 16);
            macho_buffer_append(ctx, &lc, os->segment_name, 16);
            macho_buffer_append_u64(ctx, &lc, os->address);
            macho_buffer_append_u64(ctx, &lc, os->size);
            macho_buffer_append_u32(ctx, &lc,
                                    static_cast<uint32_t>(os->file_offset));
            uint32_t al = 0;
            while ((1u << al) < os->align)
                al++;
            macho_buffer_append_u32(ctx, &lc, al);
            macho_buffer_append_u32(ctx, &lc, 0);
            macho_buffer_append_u32(ctx, &lc, 0);
            macho_buffer_append_u32(ctx, &lc, os->flags);
            uint32_t selected_2 = 0;
            if (entry == ctx->stubs_section) {
                selected_2 = 0;
            } else if (entry == ctx->got_section) {
                selected_2 = ctx->stub_count;
            } else {
                selected_2 = 0;
            }
            macho_buffer_append_u32(ctx, &lc, selected_2);
            uint32_t selected_3 = 0;
            if (entry == ctx->stubs_section) {
                selected_3 = 12;
            } else {
                selected_3 = 0;
            }
            macho_buffer_append_u32(ctx, &lc, selected_3);
            macho_buffer_append_u32(ctx, &lc, 0);
        }
    }
    MACHO_SEGMENT_COMMAND_WRITE("__LINKEDIT", segstart[ld::SegLinkedit],
                                macho_value_align_up(le_size, MACHO_PAGE_SIZE),
                                segfile[ld::SegLinkedit], le_size, 1, 1, 0, 0);
    macho_buffer_append_u32(ctx, &lc, ld::LcDyldChainedFixups);
    macho_buffer_append_u32(ctx, &lc, 16);
    macho_buffer_append_u32(
        ctx, &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + cf_off));
    macho_buffer_append_u32(ctx, &lc, static_cast<uint32_t>(cf_size));
    macho_buffer_append_u32(ctx, &lc, ld::LcDyldExportsTrie);
    macho_buffer_append_u32(ctx, &lc, 16);
    macho_buffer_append_u32(
        ctx, &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + ex_off));
    macho_buffer_append_u32(ctx, &lc, static_cast<uint32_t>(ex_size));
    macho_buffer_append_u32(ctx, &lc, ld::LcSymtab);
    macho_buffer_append_u32(ctx, &lc, 24);
    macho_buffer_append_u32(
        ctx, &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + sym_off));
    macho_buffer_append_u32(ctx, &lc, nsyms);
    macho_buffer_append_u32(
        ctx, &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + str_off));
    macho_buffer_append_u32(ctx, &lc, static_cast<uint32_t>(str_size));
    {
        std::array<uint32_t, 18> d = {
            ld::LcDysymtab,
            80,
            0,
            nlocal,
            nlocal,
            nextdef,
            nlocal + nextdef,
            nundef,
            0,
            0,
            0,
            0,
            0,
            0,
            static_cast<uint32_t>(segfile[ld::SegLinkedit] + ind_off),
            nind,
            0,
            0};
        macho_buffer_append(ctx, &lc, d.data(), sizeof d);
        macho_buffer_append_u32(ctx, &lc, 0);
        macho_buffer_append_u32(ctx, &lc, 0);
    }
    {
        size_t at = lc.length;
        macho_buffer_append_u32(ctx, &lc, ld::LcLoadDylinker);
        macho_buffer_append_u32(ctx, &lc, dylinker_sz);
        macho_buffer_append_u32(ctx, &lc, 12);
        macho_buffer_append(ctx, &lc, dylinker, strlen(dylinker) + 1);
        while (lc.length - at < dylinker_sz)
            macho_buffer_append(ctx, &lc, "", 1);
    }
    size_t uuid_at = lc.length + 8;
    macho_buffer_append_u32(ctx, &lc, ld::LcUuid);
    macho_buffer_append_u32(ctx, &lc, 24);
    macho_buffer_append_u64(ctx, &lc, 0);
    macho_buffer_append_u64(ctx, &lc, 0);
    macho_buffer_append_u32(ctx, &lc, ld::LcBuildVersion);
    macho_buffer_append_u32(ctx, &lc, 24);
    macho_buffer_append_u32(ctx, &lc, 1); /* macOS */
    uint32_t selected_4 = 0;
    if (minos) {
        selected_4 = minos;
    } else {
        selected_4 = 0x000b0000;
    }
    macho_buffer_append_u32(ctx, &lc, selected_4);
    uint32_t selected_5 = 0;
    if (macho_sdk_version) {
        selected_5 = macho_sdk_version;
    } else {
        selected_5 = minos;
    }
    macho_buffer_append_u32(ctx, &lc, selected_5);
    macho_buffer_append_u32(ctx, &lc, 0);
    macho_buffer_append_u32(ctx, &lc, ld::LcSourceVersion);
    macho_buffer_append_u32(ctx, &lc, 16);
    macho_buffer_append_u64(ctx, &lc, 0);
    macho_buffer_append_u32(ctx, &lc, ld::LcMain);
    macho_buffer_append_u32(ctx, &lc, 24);
    macho_buffer_append_u64(ctx, &lc,
                            ctx->globals[gmain].address - MACHO_IMAGE_BASE);
    macho_buffer_append_u64(ctx, &lc, 0);
    {
        size_t at = lc.length;
        macho_buffer_append_u32(ctx, &lc, ld::LcLoadDylib);
        macho_buffer_append_u32(ctx, &lc, libsys_sz);
        macho_buffer_append_u32(ctx, &lc, 24);
        macho_buffer_append_u32(ctx, &lc, 2);
        macho_buffer_append_u32(ctx, &lc, macho_version_parse("1359.40.3"));
        macho_buffer_append_u32(ctx, &lc, 0x10000);
        macho_buffer_append(ctx, &lc, libsys, strlen(libsys) + 1);
        while (lc.length - at < libsys_sz)
            macho_buffer_append(ctx, &lc, "", 1);
    }
    macho_buffer_append_u32(ctx, &lc, ld::LcCodeSignature);
    macho_buffer_append_u32(ctx, &lc, 16);
    macho_buffer_append_u32(
        ctx, &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + sig_off));
    macho_buffer_append_u32(ctx, &lc, sig_size);
    if (lc.length != 32 + sizeofcmds)
        macho_error_report(ctx,
                           "internal: load commands are %zu bytes, expected %u",
                           lc.length, 32 + sizeofcmds);
    memcpy(img, lc.bytes, lc.length);
    free(lc.bytes);

    /* section contents */
    for (auto &object : common::vspan(ctx->objects, ctx->object_count)) {
        MachoObject *o = &object;
        for (uint32_t s = 0; s < o->section_count; s++) {
            if (o->output_sections[s] == MACHO_NONE)
                continue;
            MachoOutputSection *os =
                &ctx->output_sections[o->output_sections[s]];
            if (os->zerofill)
                continue;
            memcpy(img + os->file_offset + o->section_offsets[s],
                   o->file_bytes + o->sections[s].offset, o->sections[s].size);
        }
    }
    /* stubs: adrp x16, slot@PAGE; ldr x16, [x16, slot@PAGEOFF]; br x16 */
    for (uint32_t k = 0; k < ctx->stub_count; k++) {
        uint8_t *p = img +
                     ctx->output_sections[ctx->stubs_section].file_offset +
                     12ull * k;
        uint64_t p_value = ctx->output_sections[ctx->stubs_section].address +
                           12ull * k,
                 s_value = ctx->output_sections[ctx->got_section].address +
                           8ull * ctx->globals[ctx->stub_globals[k]].got_slot;
        macho_u32_store(p, 0x90000010u);
        macho_page21_store(ctx, p, s_value, p_value, "<stubs>");
        macho_u32_store(p + 4, 0xf9400210u |
                                   static_cast<uint32_t>((s_value & 0xfff) >> 3)
                                       << 10);
        macho_u32_store(p + 8, 0xd61f0200u);
    }
    macho_relocations_process(ctx, 1, img);
    /* chained fixup words */
    for (uint32_t k = 0; k < ctx->fixup_count; k++) {
        MachoFixup *f = &ctx->fixups[k];
        uint32_t osi = MACHO_NONE;
        for (auto entry : common::vspan(order, nord)) {
            MachoOutputSection *os = &ctx->output_sections[entry];
            if (!os->zerofill && f->address >= os->address &&
                f->address < os->address + os->size)
                osi = entry;
        }
        if (osi == MACHO_NONE) {
            macho_error_report(
                ctx,
                "pointer fixup at 0x%llx is not in a section with contents",
                static_cast<unsigned long long>(f->address));
            continue;
        }
        uint64_t next = 0;
        if (k + 1 < ctx->fixup_count &&
            (ctx->fixups[k + 1].address - MACHO_IMAGE_BASE) / MACHO_PAGE_SIZE ==
                (f->address - MACHO_IMAGE_BASE) / MACHO_PAGE_SIZE) {
            uint64_t d = (ctx->fixups[k + 1].address - f->address) / 4;
            next = d;
        }
        uint64_t w = 0;
        if (f->value >> 63)
            w = 1ull << 63 | next << 51 | (f->value & 0xffffff) |
                ((f->value >> 32) & 0xff) << 24;
        else
            w = next << 51 |
                ((f->value - MACHO_IMAGE_BASE) & ((1ull << 36) - 1));
        macho_u64_store(img + ctx->output_sections[osi].file_offset +
                            (f->address - ctx->output_sections[osi].address),
                        w);
    }
    memcpy(img + segfile[ld::SegLinkedit], le.bytes, le.length);
    free(le.bytes);

    /* UUID: from the content before the signature */
    {
        uint64_t h1 = common::digest_xxh3(img, code_limit),
                 h2 = common::digest_xxh3(img + code_limit / 2,
                                          code_limit - code_limit / 2);
        std::array<uint8_t, 16> u{};
        memcpy(u.data(), &h1, 8);
        memcpy(u.data() + 8, &h2, 8);
        u[6] = (u[6] & 0x0f) | 0x30; /* name-based UUID */
        u[8] = (u[8] & 0x3f) | 0x80;
        memcpy(img + uuid_at, u.data(), 16);
    }
    /* ad-hoc linker signature */
    {
        uint8_t *sg = img + segfile[ld::SegLinkedit] + sig_off;
        macho_u32_store_big_endian(sg, 0xfade0cc0);
        macho_u32_store_big_endian(sg + 4, sig_size);
        macho_u32_store_big_endian(sg + 8, 1);
        macho_u32_store_big_endian(sg + 12, 0); /* CSSLOT_CODEDIRECTORY */
        macho_u32_store_big_endian(sg + 16, 20);
        uint8_t *cd = sg + 20;
        uint32_t idlen = static_cast<uint32_t>(strlen(ident)) + 1;
        macho_u32_store_big_endian(cd, 0xfade0c02);
        macho_u32_store_big_endian(cd + 4, cd_size);
        macho_u32_store_big_endian(cd + 8, 0x20400);
        macho_u32_store_big_endian(cd + 12,
                                   0x20002); /* CS_ADHOC | CS_LINKER_SIGNED */
        macho_u32_store_big_endian(cd + 16, 88 + idlen); /* hashOffset */
        macho_u32_store_big_endian(cd + 20, 88);         /* identOffset */
        macho_u32_store_big_endian(cd + 24, 0);          /* nSpecialSlots */
        macho_u32_store_big_endian(cd + 28, nslots);
        macho_u32_store_big_endian(cd + 32, static_cast<uint32_t>(code_limit));
        cd[36] = 32;                            /* hashSize */
        cd[37] = 2;                             /* SHA-256 */
        cd[38] = 0;                             /* platform */
        cd[39] = 12;                            /* 4 KiB pages */
        macho_u32_store_big_endian(cd + 40, 0); /* spare2 */
        macho_u32_store_big_endian(cd + 44, 0); /* scatterOffset */
        macho_u32_store_big_endian(cd + 48, 0); /* teamOffset */
        macho_u32_store_big_endian(cd + 52, 0); /* spare3 */
        macho_u64_store_big_endian(cd + 56, 0); /* codeLimit64 */
        macho_u64_store_big_endian(cd + 64,
                                   segfile[ld::SegText]); /* execSegBase */
        macho_u64_store_big_endian(cd + 72,
                                   segfilesz[ld::SegText]); /* execSegLimit */
        macho_u64_store_big_endian(cd + 80, 1); /* CS_EXECSEG_MAIN_BINARY */
        memcpy(cd + 88, ident, idlen);
        uint8_t *h = cd + 88 + idlen;
        for (uint32_t p = 0; p < nslots; p++) {
            uint64_t b = static_cast<uint64_t>(p) * 4096,
                     n = code_limit - b < 4096 ? code_limit - b : 4096;
            common::digest_sha256(img + b, n, h + 32 * p);
        }
    }
    free(order);
    free(syms);
    free(sorted);
    if (std::atomic_load(&ctx->diagnostics.error_count)) {
        free(img);
        return macho_link_finish(ctx, inputs, 1);
    }

    /* write: a fresh file (a running binary must not be overwritten in place) */
    {
        std::array<char, 4096> tmp{};
        snprintf(tmp.data(), sizeof tmp, "%s.vld-tmp.%d", out,
                 port::process_id());
        int fd = port::file_create_at(dirfd, tmp.data(), 0777);
        if (fd < 0) {
            macho_error_report(ctx, "cannot create %s: %s", tmp.data(),
                               strerror(errno));
            free(img);
            return macho_link_finish(ctx, inputs, 1);
        }
        size_t done = 0;
        while (done < filesize) {
            ptrdiff_t w =
                port::file_write_bytes(fd, img + done, filesize - done);
            if (w <= 0) {
                macho_error_report(ctx, "cannot write %s: %s", tmp.data(),
                                   strerror(errno));
                break;
            }
            done += static_cast<size_t>(w);
        }
        port::file_close(fd);
        free(img);
        if (done != filesize || port::path_rename_at(dirfd, tmp.data(), out)) {
            if (done == filesize)
                macho_error_report(ctx, "cannot rename to %s: %s", out,
                                   strerror(errno));
            port::path_remove_at(dirfd, tmp.data());
            return macho_link_finish(ctx, inputs, 1);
        }
    }
    return macho_link_finish(ctx, inputs, 0);
}

} // namespace ld
