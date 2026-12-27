/*
 * vld for macOS host programs: arm64 Mach-O MH_OBJECT files -> an MH_EXECUTE
 * that dyld runs, without ld64.  ld_main() hands a link here when its first
 * input is Mach-O.
 *
 * Scope is what vcc's Mach-O objects (macho.c) and the kernel's host
 * programs need:
 *   - inputs: MH_OBJECT arm64 objects; sections __TEXT,* and __DATA,*
 *     (zerofill included); debug sections are dropped, and of __LD's the
 *     compact unwind information becomes __TEXT,__unwind_info;
 *   - relocations: UNSIGNED (64-bit pointers), SUBTRACTOR with UNSIGNED
 *     (differences of 4 and 8 bytes), POINTER_TO_GOT, BRANCH26, PAGE21,
 *     PAGEOFF12, GOT_LOAD_PAGE21/PAGEOFF12, ADDEND; always extern (macho.c
 *     relocates against symbols);
 *   - libraries: libSystem (-lc -lm -lpthread -ldl -lSystem are all
 *     libSystem) and libc++ (-lc++, with libc++abi); undefined symbols must
 *     be exported by the SDK's .tbd files of them (arm64e targets, which
 *     arm64 links against).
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
#include "common/bytes.h"
#include "common/keep-extremum.h"
#include <array>
#include "common/attributes.h"
#include "common/block-arena.h"
#include "port/fd.h"
#include "port/file.h"
#include "common/literal.h"
#include "ld/ld.h"
#include "unwind-info.h"
#include "common/digest.h"
#include "common/hash-table.h"
#include "common/vector.h"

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
#include "common/buffer.h"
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
    bool local; /* one object's own symbol that has a GOT slot: no name here */
    bool
        strong_reference; /* some object references it without weak_reference */
    uint64_t common_size; /* common: size */
    uint32_t common_alignment;
    uint32_t import_index;           /* index in imports, or MACHO_NONE */
    uint32_t got_slot, stub_slot;    /* slots, or MACHO_NONE */
    uint32_t first_reference_object; /* first referencing object */
    uint64_t address;                /* final address of a definition */
};
/* a pointer dyld fills in: an import's address plus HIGH, or VALUE, an address in
   the image, with HIGH as its top byte (type_info's mark on a name that is not
   unique) */
struct MachoFixup {
    uint64_t address;
    uint64_t value;
    uint32_t import_index; /* MACHO_NONE: no import */
    uint8_t high;
};

/* a function's unwind information, its places as an input section's bytes */
struct MachoUnwindEntry {
    uint32_t object;
    uint32_t function_section;
    uint32_t length;
    uint32_t encoding;     /* with its LSDA's and personality routine's bits */
    uint32_t lsda_section; /* MACHO_NONE: no LSDA */
    uint64_t function_offset, lsda_offset;
    /* under UnwindModeDwarf: the FDE, in the object's __eh_frame */
    uint32_t fde_section;
    uint64_t fde_offset;
};

/*
 * One Mach-O link's state, created by macho_link and freed by
 * macho_context_destroy.  The libSystem export table below is process-wide
 * (read once, by macho_libraries_load).
 */
struct MachoContext {
    ld::Diagnostics
        diagnostics; /* at most 20 errors, without lld's announcement */
    common::BlockArena<size_t{1} << 20> memory;
    MachoObject *objects;
    uint32_t object_count;
    uint32_t
        object_capacity; /* (the inputs and the members all the archives may add) */
    common::vector<MachoOutputSection> output_sections;
    const char *runtime_archive; /* libvcc.a, or null */
    uint32_t library_count;      /* of macho_libraries, the first ones */
    uint32_t text_section, stubs_section,
        got_section; /* output sections, or MACHO_NONE */
    common::vector<MachoGlobalSymbol> globals;
    common::unordered_map<common::StringKey, uint32_t> global_ids; /* by name */
    common::vector<MachoFixup> fixups;
    common::vector<uint32_t> imports;                   /* global ids */
    common::vector<uint32_t> got_globals, stub_globals; /* slot -> global */
    common::vector<MachoUnwindEntry> unwind_entries;    /* by address */
    common::vector<uint32_t> personalities;             /* global ids */
    uint32_t unwind_section; /* __unwind_info, or MACHO_NONE */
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

static inline uint32_t macho_u32_load(const void *p)
{
    uint32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}
/* ---------------- inputs ---------------- */

/* output sections */

static uint32_t macho_output_section_get(MachoContext *ctx, const char *seg,
                                         const char *name, uint32_t flags)
{
    for (uint32_t i = 0; i < ctx->output_sections.size(); i++)
        if (!strncmp(ctx->output_sections[i].segment_name, seg, 16) &&
            !strncmp(ctx->output_sections[i].name, name, 16))
            return i;
    MachoOutputSection added{};
    MachoOutputSection *o = &added;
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
    ctx->output_sections.push_back(added);
    return ctx->output_sections.size() - 1;
}

/* globals */

static common::StringKey macho_name_key(const char *name)
{
    return common::string_key(name, static_cast<uint32_t>(strlen(name)));
}

/* the id of the global called name; a new one when add, else MACHO_NONE */
static uint32_t macho_global_find_or_add(MachoContext *ctx, const char *name,
                                         bool add)
{
    common::StringKey key = macho_name_key(name);
    if (auto known = ctx->global_ids.find(key); known != ctx->global_ids.end())
        return known->second;
    if (!add)
        return MACHO_NONE;
    MachoGlobalSymbol g{};
    g.name = name;
    g.object = g.symbol = g.import_index = g.got_slot = g.stub_slot =
        g.first_reference_object = MACHO_NONE;
    ctx->global_ids.try_emplace(key, ctx->globals.size());
    ctx->globals.push_back(g);
    return ctx->globals.size() - 1;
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

/* the shared libraries a program can be linked with, in the order of their ordinals */
struct MachoLibrary {
    const char *stub;    /* its .tbd file, in the SDK's usr/lib */
    const char *install; /* what dyld loads */
    const char *version;
    char *text; /* the file, NUL-terminated */
    common::unordered_set<common::StringKey> exports; /* in that text */
};
constexpr uint32_t MachoLibraryCount = 2; /* libSystem, libc++ */
static std::array<MachoLibrary, MachoLibraryCount> macho_libraries = {{
    {.stub = "libSystem.B.tbd",
     .install = "/usr/lib/libSystem.B.dylib",
     .version = "1359.40.3"},
    {.stub = "libc++.tbd",
     .install = "/usr/lib/libc++.1.dylib",
     .version = "1"},
}};
static uint32_t macho_sdk_version; /* SDKSettings "Version", xxxx.yy.zz */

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
 * target, over all documents (the library and those it re-exports).
 * Names are NUL-terminated in place.
 */
static bool macho_library_read(MachoContext *ctx, MachoLibrary *library)
{
    std::array<char, 1024> path{};
    snprintf(path.data(), sizeof path, "%s/usr/lib/%s", macho_sdk_root_find(),
             library->stub);
    size_t n = 0;
    if (!(library->text = static_cast<char *>(
              port::file_read(port::CURRENT_DIR, path.data(), &n)))) {
        macho_error_report(ctx, "cannot read %s: %s", path.data(),
                           strerror(errno));
        return false;
    }
    snprintf(path.data(), sizeof path, "%s/SDKSettings.json",
             macho_sdk_root_find());
    size_t js_size = 0;
    char *js = static_cast<char *>(
        port::file_read(port::CURRENT_DIR, path.data(), &js_size));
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
    char *p = library->text, *end = library->text + n;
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
            if (arm && e > b)
                library->exports.insert(
                    common::string_key(b, static_cast<uint32_t>(e - b)));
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

/* the export tables, read by the first link that needs them; links run concurrently, so the
   first one reads them under a lock and the others wait for it */
static bool macho_libraries_load(MachoContext *ctx)
{
    static port::Mutex lock = PORT_MUTEX_INIT;
    port::task_mutex_lock(&lock);
    bool ok = true;
    for (uint32_t i = 0; ok && i < ctx->library_count; i++)
        ok = macho_libraries[i].text ||
             macho_library_read(ctx, &macho_libraries[i]);
    port::mutex_unlock(&lock);
    return ok;
}

/* the ordinal (from 1) of the link's library that exports a name; 0: none */
static uint32_t macho_library_exporting(const MachoContext *ctx,
                                        const char *name)
{
    for (uint32_t i = 0; i < ctx->library_count; i++)
        if (macho_libraries[i].exports.contains(macho_name_key(name)))
            return i + 1;
    return 0;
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
                ctx->memory.allocate_zeroed(ns * sizeof(MachoSectionHeader)));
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

static void macho_rebase_add(MachoContext *ctx, uint64_t place, uint64_t value)
{
    constexpr int high_shift = 56;
    constexpr uint64_t address_mask = (1ull << high_shift) - 1;
    ctx->fixups.push_back({.address = place,
                           .value = value & address_mask,
                           .import_index = MACHO_NONE,
                           .high = static_cast<uint8_t>(value >> high_shift)});
}
static void macho_bind_add(MachoContext *ctx, uint64_t place, uint32_t import,
                           uint8_t addend)
{
    ctx->fixups.push_back(
        {.address = place, .value = 0, .import_index = import, .high = addend});
}

static uint32_t macho_import_index(MachoContext *ctx, uint32_t g)
{
    if (ctx->globals[g].import_index == MACHO_NONE) {
        ctx->globals[g].import_index = ctx->imports.size();
        ctx->imports.push_back(g);
    }
    return ctx->globals[g].import_index;
}
/* the global that stands for a symbol of one object, for a GOT slot of its own */
static uint32_t macho_local_global_add(MachoContext *ctx, uint32_t object,
                                       uint32_t symbol)
{
    MachoGlobalSymbol g{};
    g.name = macho_object_symbol_name(&ctx->objects[object], symbol);
    g.object = object;
    g.symbol = symbol;
    g.local = true;
    g.import_index = g.got_slot = g.stub_slot = g.first_reference_object =
        MACHO_NONE;
    ctx->globals.push_back(g);
    return ctx->globals.size() - 1;
}
static uint32_t macho_got_slot_index(MachoContext *ctx, uint32_t g)
{
    if (ctx->globals[g].got_slot == MACHO_NONE) {
        ctx->globals[g].got_slot = ctx->got_globals.size();
        ctx->got_globals.push_back(g);
    }
    return ctx->globals[g].got_slot;
}
static uint32_t macho_stub_index(MachoContext *ctx, uint32_t g)
{
    if (ctx->globals[g].stub_slot == MACHO_NONE) {
        macho_got_slot_index(ctx, g);
        ctx->globals[g].stub_slot = ctx->stub_globals.size();
        ctx->stub_globals.push_back(g);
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
    vbytes_store_u32(loc, ins | static_cast<uint32_t>(d & 3) << 29 |
                              static_cast<uint32_t>((d >> 2) & 0x7ffff) << 5);
}
static void macho_lo12_store(uint8_t *loc, uint64_t s)
{
    uint32_t ins = macho_u32_load(loc);
    int sh = macho_load_store_scale(ins);
    uint32_t imm = static_cast<uint32_t>(s & 0xfff) >> sh;
    vbytes_store_u32(loc, (ins & ~(0xfffu << 10)) | imm << 10);
}

/* the output address of an address inside the object's section number (from 1);
   false: the section is not in the output */
static bool macho_section_address(const MachoContext *ctx, const MachoObject *o,
                                  uint32_t number, uint64_t inside,
                                  uint64_t *address)
{
    if (!number || number > o->section_count)
        return false;
    uint32_t s = number - 1;
    if (o->output_sections[s] == MACHO_NONE ||
        inside - o->sections[s].address > o->sections[s].size)
        return false;
    *address = ctx->output_sections[o->output_sections[s]].address +
               o->section_offsets[s] + (inside - o->sections[s].address);
    return true;
}

/* the UNSIGNED half of a pair: t - subtrahend, plus what the slot holds */
static void macho_difference_store(MachoContext *ctx, const MachoObject *o,
                                   const MachoTarget &t, uint64_t subtrahend,
                                   uint32_t len, const uint8_t *slot,
                                   uint8_t *loc)
{
    if (t.is_import || (len != 2 && len != 3)) {
        macho_error_report(ctx, "%s: unsupported difference of symbols",
                           o->path);
        return;
    }
    if (len == 3) {
        uint64_t value = 0;
        memcpy(&value, slot, 8);
        value += t.address - subtrahend;
        memcpy(loc, &value, 8);
        return;
    }
    int32_t in_place = 0;
    memcpy(&in_place, slot, 4);
    int64_t value = static_cast<int64_t>(t.address - subtrahend) + in_place;
    if (value < INT32_MIN || value > INT32_MAX)
        macho_error_report(ctx, "%s: a 4-byte difference is out of range",
                           o->path);
    vbytes_store_u32(loc, static_cast<uint32_t>(value));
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
            bool has_subtrahend = false; /* the next UNSIGNED ends a pair */
            uint64_t subtrahend = 0;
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
                if (!ext && type == ld::RUnsigned && len == 3 && !pcrel &&
                    !has_subtrahend && !os->zerofill) {
                    /* the place is an address in the object */
                    uint64_t inside = 0;
                    memcpy(&inside, o->file_bytes + x->offset + a, 8);
                    uint64_t target = 0;
                    if (!macho_section_address(ctx, o, symnum, inside, &target))
                        macho_error_report(ctx, "%s: a pointer to no section",
                                           o->path);
                    else if (!pass)
                        macho_rebase_add(ctx, secaddr + a, target);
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
                if (has_subtrahend && type != ld::RUnsigned) {
                    macho_error_report(
                        ctx, "%s: SUBTRACTOR without its UNSIGNED", o->path);
                    has_subtrahend = false;
                }
                switch (type) {
                case ld::RSubtractor:
                    if (t.is_import)
                        macho_error_report(
                            ctx, "%s: a difference from imported %s", o->path,
                            ctx->globals[t.global].name);
                    has_subtrahend = true;
                    subtrahend = t.address;
                    break;
                case ld::RUnsigned: {
                    if (has_subtrahend) {
                        has_subtrahend = false;
                        if (pass && !os->zerofill)
                            macho_difference_store(
                                ctx, o, t, subtrahend, len,
                                o->file_bytes + x->offset + a, loc);
                        break;
                    }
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
                            macho_bind_add(ctx, p,
                                           ctx->globals[t.global].import_index,
                                           static_cast<uint8_t>(inplace));
                        else
                            macho_rebase_add(
                                ctx, p,
                                t.address + static_cast<uint64_t>(inplace));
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
                    vbytes_store_u32(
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
                        vbytes_store_u32(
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
                            vbytes_store_u32(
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
                case ld::RPointerToGot: {
                    if (len != 2 || !pcrel) {
                        macho_error_report(
                            ctx, "%s: unsupported POINTER_TO_GOT relocation",
                            o->path);
                        break;
                    }
                    if (t.global == MACHO_NONE)
                        t.global = o->global_ids[symnum] =
                            macho_local_global_add(ctx, oi, symnum);
                    uint32_t slot = macho_got_slot_index(ctx, t.global);
                    if (!pass)
                        break;
                    uint64_t entry =
                        ctx->output_sections[ctx->got_section].address +
                        8ull * slot;
                    int32_t in_place = 0;
                    memcpy(&in_place, o->file_bytes + x->offset + a, 4);
                    vbytes_store_u32(
                        loc, static_cast<uint32_t>(
                                 entry - p + static_cast<uint64_t>(a_value) +
                                 static_cast<uint64_t>(int64_t{in_place})));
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

/* ---------------- unwind information ---------------- */

/* a relocation's symbol or section, and the address in the object it names.
   False: the symbol is not defined in this object */
static bool macho_object_target(const MachoObject *o, uint32_t info,
                                uint64_t in_place, uint32_t *section,
                                uint64_t *offset)
{
    uint32_t number = info & 0xffffff;
    uint64_t address = in_place;
    if (info >> 27 & 1) {
        if (number >= o->symbol_count ||
            (o->symbols[number].type & ld::NType) != ld::NSect)
            return false;
        address += o->symbols[number].value;
        number = o->symbols[number].section_number;
    }
    if (!number || number > o->section_count)
        return false;
    *section = number - 1;
    *offset = address - o->sections[*section].address;
    return *offset <= o->sections[*section].size;
}

/* an object's FDEs: each one's function, and where the FDE is in __eh_frame */
struct MachoFrameDescription {
    uint32_t function_section;
    uint64_t function_offset;
    uint32_t fde_section;
    uint64_t fde_offset;
};

/* the function of an FDE is the difference in its second word pair (pc-relative,
   8 bytes: UNSIGNED function, SUBTRACTOR some symbol) */
static void macho_frames_collect(const MachoObject *o,
                                 common::vector<MachoFrameDescription> *frames)
{
    for (uint32_t s = 0; s < o->section_count; s++) {
        const MachoSectionHeader *x = &o->sections[s];
        if (strncmp(x->section_name, "__eh_frame", 16) != 0)
            continue;
        const uint8_t *bytes = o->file_bytes + x->offset;
        const auto *relocations = static_cast<const MachoRelocation *>(
            static_cast<const void *>(o->file_bytes + x->relocations_offset));
        common::unordered_map<uint32_t, uint32_t> pairs; /* place: UNSIGNED */
        for (uint32_t r = 1; r < x->relocation_count; r++)
            if (relocations[r].info >> 28 == ld::RUnsigned &&
                relocations[r - 1].info >> 28 == ld::RSubtractor)
                pairs.try_emplace(static_cast<uint32_t>(relocations[r].address),
                                  r);
        for (uint64_t at = 0; at + 8 <= x->size;) {
            uint32_t length = macho_u32_load(bytes + at);
            if (!length || at + 4 + length > x->size)
                break;
            bool described = macho_u32_load(bytes + at + 4) != 0; /* no CIE */
            auto pair = pairs.find(static_cast<uint32_t>(at + 8));
            if (described && length >= 12 && pair != pairs.end()) {
                const MachoRelocation &function = relocations[pair->second];
                uint32_t from = relocations[pair->second - 1].info & 0xffffff;
                uint64_t in_place = 0;
                memcpy(&in_place, bytes + at + 8, 8);
                MachoFrameDescription found{.fde_section = s, .fde_offset = at};
                /* in place: what is left of function - here, here being an
                   offset from the subtracted symbol */
                if (from < o->symbol_count &&
                    macho_object_target(
                        o, function.info,
                        in_place + x->address + at + 8 - o->symbols[from].value,
                        &found.function_section, &found.function_offset))
                    frames->push_back(found);
            }
            at += 4 + uint64_t{length};
        }
        pairs.release();
    }
}

/* the index of a personality routine, from 1, in the encodings' bits */
static uint32_t macho_personality_bits(MachoContext *ctx, const MachoObject *o,
                                       uint32_t global)
{
    uint32_t index = 0;
    while (index < ctx->personalities.size() &&
           ctx->personalities[index] != global)
        index++;
    if (index == ctx->personalities.size()) {
        if (index == ld::UnwindPersonalitiesMax) {
            macho_error_report(ctx, "%s: more than %u personality routines",
                               o->path, ld::UnwindPersonalitiesMax);
            return 0;
        }
        ctx->personalities.push_back(global);
        macho_got_slot_index(ctx, global);
    }
    return (index + 1) << ld::UnwindPersonalityShift;
}

/* the entries of an object's __LD,__compact_unwind, 32 bytes each: function,
   length, encoding, personality routine, LSDA */
static void macho_object_unwind_collect(MachoContext *ctx, uint32_t object)
{
    constexpr uint32_t entry_size = 32;
    const MachoObject *o = &ctx->objects[object];
    common::vector<MachoFrameDescription> frames;
    bool frames_collected = false;
    for (uint32_t s = 0; s < o->section_count; s++) {
        const MachoSectionHeader *x = &o->sections[s];
        if (strncmp(x->segment_name, "__LD", 16) != 0 ||
            strncmp(x->section_name, "__compact_unwind", 16) != 0)
            continue;
        const uint8_t *bytes = o->file_bytes + x->offset;
        const auto *relocations = static_cast<const MachoRelocation *>(
            static_cast<const void *>(o->file_bytes + x->relocations_offset));
        uint32_t first = ctx->unwind_entries.size();
        auto count = static_cast<uint32_t>(x->size / entry_size);
        for (uint32_t k = 0; k < count; k++) {
            const uint8_t *entry = bytes + size_t{k} * entry_size;
            ctx->unwind_entries.push_back(
                {.object = object,
                 .function_section = MACHO_NONE,
                 .length = macho_u32_load(entry + 8),
                 .encoding = macho_u32_load(entry + 12),
                 .lsda_section = MACHO_NONE,
                 .fde_section = MACHO_NONE});
        }
        for (const auto &r : common::vspan(relocations, x->relocation_count)) {
            auto at = static_cast<uint32_t>(r.address);
            if (r.info >> 28 != ld::RUnsigned || at / entry_size >= count ||
                at % 8) {
                macho_error_report(ctx, "%s: bad compact unwind relocation",
                                   o->path);
                break;
            }
            MachoUnwindEntry *to =
                &ctx->unwind_entries[first + at / entry_size];
            uint64_t in_place = 0;
            memcpy(&in_place, bytes + at, 8);
            bool found = true;
            if (at % entry_size == 0) {
                found = macho_object_target(o, r.info, in_place,
                                            &to->function_section,
                                            &to->function_offset);
            } else if (at % entry_size == 24) {
                found = macho_object_target(
                    o, r.info, in_place, &to->lsda_section, &to->lsda_offset);
                to->encoding |= ld::UnwindHasLsda;
            } else {
                uint32_t symbol = r.info & 0xffffff;
                found = at % entry_size == 16 && (r.info >> 27 & 1) &&
                        symbol < o->symbol_count &&
                        o->global_ids[symbol] != MACHO_NONE;
                if (found)
                    to->encoding |=
                        macho_personality_bits(ctx, o, o->global_ids[symbol]);
            }
            if (!found) {
                macho_error_report(ctx, "%s: bad compact unwind entry",
                                   o->path);
                break;
            }
        }
        for (uint32_t k = first; k < ctx->unwind_entries.size(); k++) {
            MachoUnwindEntry *e = &ctx->unwind_entries[k];
            if ((e->encoding & ld::UnwindModeMask) != ld::UnwindModeDwarf)
                continue;
            if (!frames_collected)
                macho_frames_collect(o, &frames);
            frames_collected = true;
            e->encoding &= ~ld::UnwindDwarfOffsetMask;
            for (const auto &frame : frames)
                if (frame.function_section == e->function_section &&
                    frame.function_offset == e->function_offset) {
                    e->fde_section = frame.fde_section;
                    e->fde_offset = frame.fde_offset;
                }
            if (e->fde_section == MACHO_NONE)
                macho_error_report(ctx,
                                   "%s: no FDE for a function that DWARF "
                                   "describes",
                                   o->path);
        }
    }
    frames.release();
}

/* where the entry's function starts in its output section */
static uint64_t macho_unwind_function(const MachoContext *ctx,
                                      const MachoUnwindEntry &e)
{
    return ctx->objects[e.object].section_offsets[e.function_section] +
           e.function_offset;
}

/* a place in an object's section, from the image's start */
static uint32_t macho_image_offset(const MachoContext *ctx, uint32_t object,
                                   uint32_t input, uint64_t offset)
{
    const MachoObject &o = ctx->objects[object];
    return static_cast<uint32_t>(
        ctx->output_sections[o.output_sections[input]].address +
        o.section_offsets[input] + offset - MACHO_IMAGE_BASE);
}

/* the ranges of __unwind_info.  Before the layout the addresses are of no use,
   but the ranges are already as many, for a function's place in its section is
   known.  A run of functions with one encoding is one range */
static uint32_t macho_unwind_ranges(const MachoContext *ctx,
                                    common::vector<UnwindRange> *ranges)
{
    uint32_t end = 0;
    uint32_t section = MACHO_NONE;
    uint64_t end_in_section = 0;
    for (const MachoUnwindEntry &e : ctx->unwind_entries) {
        const MachoObject &o = ctx->objects[e.object];
        uint64_t start = macho_unwind_function(ctx, e);
        uint32_t output = o.output_sections[e.function_section];
        /* what no entry describes, but for the padding between two functions */
        constexpr uint64_t padding = 16;
        bool gap = section != MACHO_NONE &&
                   (section != output || start >= end_in_section + padding);
        if (gap)
            ranges->push_back({.function = end, .encoding = 0, .lsda = 0});
        UnwindRange range{.function = macho_image_offset(ctx, e.object,
                                                         e.function_section,
                                                         e.function_offset),
                          .encoding = e.encoding,
                          .lsda = 0};
        if (e.lsda_section != MACHO_NONE)
            range.lsda = macho_image_offset(ctx, e.object, e.lsda_section,
                                            e.lsda_offset);
        bool dwarf = e.fde_section != MACHO_NONE;
        if (dwarf)
            range.encoding |= static_cast<uint32_t>(
                o.section_offsets[e.fde_section] + e.fde_offset);
        bool folded = !ranges->empty() && !dwarf &&
                      e.lsda_section == MACHO_NONE &&
                      ranges->back().encoding == range.encoding;
        if (!folded)
            ranges->push_back(range);
        section = output;
        end_in_section = start + e.length;
        end = range.function + e.length;
    }
    return end;
}

/* gathers the objects' unwind information and gives __unwind_info its size */
static void macho_unwind_collect(MachoContext *ctx)
{
    for (uint32_t i = 0; i < ctx->object_count; i++)
        macho_object_unwind_collect(ctx, i);
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return;
    /* a function of a section the output drops has nothing to unwind */
    uint32_t kept = 0;
    for (uint32_t i = 0; i < ctx->unwind_entries.size(); i++) {
        const MachoUnwindEntry e = ctx->unwind_entries[i];
        if (e.function_section != MACHO_NONE &&
            ctx->objects[e.object].output_sections[e.function_section] !=
                MACHO_NONE)
            ctx->unwind_entries[kept++] = e;
    }
    while (ctx->unwind_entries.size() > kept)
        ctx->unwind_entries.pop_back();
    if (ctx->unwind_entries.empty())
        return;
    /* the text section is laid out first, then the others by their number */
    std::sort(
        ctx->unwind_entries.begin(), ctx->unwind_entries.end(),
        [ctx](const MachoUnwindEntry &x, const MachoUnwindEntry &y) {
            uint32_t a =
                ctx->objects[x.object].output_sections[x.function_section];
            uint32_t b =
                ctx->objects[y.object].output_sections[y.function_section];
            if (a != b)
                return a < b;
            return macho_unwind_function(ctx, x) <
                   macho_unwind_function(ctx, y);
        });
    ctx->unwind_section =
        macho_output_section_get(ctx, "__TEXT", "__unwind_info", 0);
    common::vector<UnwindRange> ranges;
    macho_unwind_ranges(ctx, &ranges);
    uint32_t lsdas = 0;
    for (const MachoUnwindEntry &e : ctx->unwind_entries)
        if (e.lsda_section != MACHO_NONE)
            lsdas++;
    MachoOutputSection *section = &ctx->output_sections[ctx->unwind_section];
    section->align = 4;
    section->size =
        ld::unwind_info_size(ranges.size(), lsdas, ctx->personalities.size());
    ranges.release();
}

static void macho_unwind_write(MachoContext *ctx, uint8_t *img)
{
    if (ctx->unwind_section == MACHO_NONE)
        return;
    common::vector<UnwindRange> ranges;
    uint32_t end = macho_unwind_ranges(ctx, &ranges);
    common::vector<uint32_t> personalities;
    for (uint32_t global : ctx->personalities)
        personalities.push_back(static_cast<uint32_t>(
            ctx->output_sections[ctx->got_section].address +
            8ull * ctx->globals[global].got_slot - MACHO_IMAGE_BASE));
    common::Buffer bytes = {};
    ld::unwind_info_append(&bytes, ranges, end, personalities);
    const MachoOutputSection &section =
        ctx->output_sections[ctx->unwind_section];
    if (bytes.n != section.size)
        macho_error_report(
            ctx, "internal: __unwind_info is %zu bytes, not %llu", bytes.n,
            static_cast<unsigned long long>(section.size));
    else
        memcpy(img + section.file_offset, bytes.p, bytes.n);
    common::buffer_release(&bytes);
    personalities.release();
    ranges.release();
}

/* ---------------- output helpers ---------------- */

/* the global ids in ids[0..n) in the order of their names (unique, so any
   sort gives one order) */
static void macho_global_ids_sort_by_name(MachoContext *ctx, uint32_t *ids,
                                          uint32_t n)
{
    std::sort(ids, ids + n, [ctx](uint32_t x, uint32_t y) {
        return strcmp(ctx->globals[x].name, ctx->globals[y].name) < 0;
    });
}

/* a library's LC_LOAD_DYLIB, its name padded */
static uint32_t macho_load_dylib_size(const MachoLibrary &library)
{
    return static_cast<uint32_t>(
        common::align_up_power(24 + strlen(library.install) + 1, 8));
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
    ctx->output_sections.release();
    ctx->globals.release();
    ctx->global_ids.release();
    ctx->fixups.release();
    ctx->unwind_entries.release();
    ctx->personalities.release();
    ctx->imports.release();
    ctx->got_globals.release();
    ctx->stub_globals.release();
    ctx->memory.release();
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

/* one link; the state is the link's own (struct macho_context), so several can run at once; only the libSystem export table is shared (macho_libraries_load) */
static int macho_link_finish(MachoContext *ctx, int status)
{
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
    *bytes = static_cast<uint8_t *>(ctx->memory.allocate_zeroed(*size + 8));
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
            !(macho_libraries_load(ctx) && macho_library_exporting(ctx, name)))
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
    common::ArchiveMember m{};

    common::archive_cursor_init(&cursor, bytes, size);
    cursor.offset = common::VarchiveMagicSize;
    while (common::archive_member_next(&cursor, &m)) {
        common::archive_cursor_advance(&cursor, &m);
        files++;
    }
    auto *member = static_cast<MachoObject *>(
        ctx->memory.allocate_zeroed((files + size_t{1}) * sizeof(MachoObject)));
    bool *taken = static_cast<bool *>(
        ctx->memory.allocate_zeroed((files + size_t{1}) * sizeof(bool)));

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
        /* (a cross link: the runtime beside the tool is the host's) */
        if (path == ctx->runtime_archive &&
            (o->size < 4 || macho_u32_load(o->file_bytes) != 0xfeedfacf))
            continue;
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
                full = true;
                break;
            }
            taken[i] = true;
            progress = true;
            ctx->objects[ctx->object_count++] = member[i];
        }
    }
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
    char *path = static_cast<char *>(ctx->memory.allocate_zeroed(n));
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
    ctx->text_section = ctx->stubs_section = ctx->got_section =
        ctx->unwind_section = MACHO_NONE;
    ctx->library_count = 1; /* libSystem */
    const char *out = "a.out";
    const char **inputs =
        static_cast<const char **>(ctx->memory.allocate_zeroed(
            static_cast<size_t>(argc) * sizeof(char *)));
    uint32_t ninputs = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc) {
            out = argv[++i];
            continue;
        }
        if (!strncmp(a, "-l", 2)) {
            const char *l = a + 2;
            if (!strcmp(l, "c++") || !strcmp(l, "c++abi")) {
                ctx->library_count = MachoLibraryCount;
                continue;
            }
            if (strcmp(l, "c") && strcmp(l, "m") && strcmp(l, "pthread") &&
                strcmp(l, "dl") && strcmp(l, "System"))
                macho_error_report(
                    ctx,
                    "library -l%s is not supported (only libSystem and "
                    "libc++)",
                    l);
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
        return macho_link_finish(ctx, 1);

    /* read inputs: objects first, then archives (and libvcc.a) for what they leave undefined */
    const char *runtime = macho_runtime_archive(ctx);
    ctx->runtime_archive = runtime;
    ctx->object_capacity = ninputs + MachoArchiveMembersMax;
    ctx->objects = static_cast<MachoObject *>(ctx->memory.allocate_zeroed(
        ctx->object_capacity * sizeof(MachoObject)));
    const char **archives = static_cast<const char **>(
        ctx->memory.allocate_zeroed((ninputs + 1) * sizeof(char *)));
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
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, 1);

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
        o->output_sections =
            static_cast<uint32_t *>(ctx->memory.allocate_zeroed(
                (o->section_count + 1) * sizeof(uint32_t)));
        o->section_offsets =
            static_cast<uint64_t *>(ctx->memory.allocate_zeroed(
                (o->section_count + 1) * sizeof(uint64_t)));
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
            os->size = common::align_up_power(os->size, al);
            o->output_sections[s] = osi;
            o->section_offsets[s] = os->size;
            os->size += x->size;
        }
    }

    /* symbols */
    for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
        MachoObject *o = &ctx->objects[oi];
        o->global_ids = static_cast<uint32_t *>(ctx->memory.allocate_zeroed(
            (o->symbol_count + 1) * sizeof(uint32_t)));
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
    for (uint32_t g = 0; g < ctx->globals.size(); g++)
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
            os->size = common::align_up_power(os->size, al);
            ctx->globals[g].address = os->size; /* offset until layout */
            os->size += ctx->globals[g].common_size;
        }
    /* undefined -> imports from libSystem */
    bool need_sys = false;
    for (const auto &global : ctx->globals)
        if (global.object == MACHO_NONE && !global.common)
            need_sys = true;
    if (need_sys && !macho_libraries_load(ctx))
        return macho_link_finish(ctx, 1);
    if (!macho_sdk_version)
        macho_libraries_load(ctx);
    for (uint32_t g = 0; g < ctx->globals.size(); g++) {
        MachoGlobalSymbol *x = &ctx->globals[g];
        if (x->object != MACHO_NONE || x->common)
            continue;
        /* the image's header, as ld64 defines them */
        if (!strcmp(x->name, "___dso_handle") ||
            !strcmp(x->name, "__mh_execute_header")) {
            x->address = MACHO_IMAGE_BASE;
            continue;
        }
        /* a weak reference to a symbol nothing defines (the _ZTH of an
           extern thread_local) binds as a weak import: null at run time */
        if (!macho_library_exporting(ctx, x->name) && !x->strong_reference) {
            macho_import_index(ctx, g);
            continue;
        }
        if (!macho_library_exporting(ctx, x->name)) {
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
        return macho_link_finish(ctx, 1);

    /* scan relocations: stubs, GOT slots, pointer fixups (addresses come later) */
    /* (pass 0 needs no addresses except for fixups, which are redone after layout) */
    macho_relocations_process(ctx, 0, nullptr);
    macho_unwind_collect(ctx);
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, 1);
    ctx->output_sections[ctx->stubs_section].size =
        12ull * ctx->stub_globals.size();
    ctx->output_sections[ctx->got_section].size =
        8ull * ctx->got_globals.size();

    /* output order: per segment, __text/__stubs first, zerofill last */
    uint32_t *order = static_cast<uint32_t *>(ctx->memory.allocate_zeroed(
                 (ctx->output_sections.size() + 1) * sizeof(uint32_t))),
             nord = 0;
    /* __thread_data ends the file-backed sections and __thread_bss starts the
     * zerofill ones, so the two are adjacent: the TLV template is one range */
    for (int seg = 0; seg < ld::SegLinkedit; seg++)
        for (int zf = 0; zf < 2; zf++)
            for (int tls_pass = 0; tls_pass < 2; tls_pass++)
                for (uint32_t i = 0; i < ctx->output_sections.size(); i++) {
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
    const char *dylinker = "/usr/lib/dyld";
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
        common::align_up_power(12 + strlen(dylinker) + 1, 8));
    for (uint32_t i = 0; i < ctx->library_count; i++)
        sizeofcmds += macho_load_dylib_size(macho_libraries[i]);
    sizeofcmds += 16 + 16 + 24 + 80 + dylinker_sz + 24 + 24 + 16 + 24 + 16;
    /* chained fixups, exports trie, symtab, dysymtab, dylinker, uuid, build version,
	 * source version, main, code signature; the load dylibs */
    uint32_t ncmds = nsegs + 10 + ctx->library_count;

    /* layout */
    uint64_t addr = MACHO_IMAGE_BASE + 32 + sizeofcmds,
             segstart[ld::MachoSegmentCount], segend[ld::MachoSegmentCount],
             segfile[ld::MachoSegmentCount], segfilesz[ld::MachoSegmentCount];
    uint64_t fileoff = 0;
    segstart[ld::SegText] = MACHO_IMAGE_BASE;
    segfile[ld::SegText] = 0;
    for (int seg = 0; seg < ld::SegLinkedit; seg++) {
        if (seg > ld::SegText) {
            segstart[seg] = addr =
                common::align_up_power(addr, MACHO_PAGE_SIZE);
            segfile[seg] = fileoff =
                common::align_up_power(fileoff, MACHO_PAGE_SIZE);
        }
        uint64_t fend = segstart[seg];
        for (auto entry : common::vspan(order, nord)) {
            MachoOutputSection *os = &ctx->output_sections[entry];
            if (os->segment_index != seg)
                continue;
            addr = common::align_up_power(addr, os->align);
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
        segend[seg] = common::align_up_power(addr, MACHO_PAGE_SIZE);
        if (seg == ld::SegText) {
            segend[seg] = common::align_up_power(addr, MACHO_PAGE_SIZE);
            segfilesz[seg] = segend[seg] - segstart[seg];
        } else {
            if (segpresent[static_cast<size_t>(seg)] &&
                fend > segstart[static_cast<size_t>(seg)]) {
                segfilesz[seg] = common::align_up_power(fend - segstart[seg],
                                                        MACHO_PAGE_SIZE);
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
    segstart[ld::SegLinkedit] = common::align_up_power(addr, MACHO_PAGE_SIZE);
    segfile[ld::SegLinkedit] = common::align_up_power(fileoff, MACHO_PAGE_SIZE);

    if (ctx->has_tlv) {
        ctx->tlv_template_base = UINT64_MAX;
        for (auto &os : ctx->output_sections) {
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
    for (uint32_t g = 0; g < ctx->globals.size(); g++) {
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
    ctx->fixups.clear();
    {
        uint32_t keep_ngot = ctx->got_globals.size(),
                 keep_nstub = ctx->stub_globals.size();
        macho_relocations_process(
            ctx, 0,
            nullptr); /* slots are idempotent; fixups recorded with final addresses */
        if (ctx->got_globals.size() != keep_ngot ||
            ctx->stub_globals.size() != keep_nstub)
            macho_error_report(ctx, "internal: slot count changed");
    }
    for (uint32_t k = 0; k < ctx->got_globals.size(); k++) {
        uint32_t g = ctx->got_globals[k];
        uint64_t at = ctx->output_sections[ctx->got_section].address + 8ull * k;
        if (ctx->globals[g].import_index != MACHO_NONE)
            macho_bind_add(ctx, at, ctx->globals[g].import_index, 0);
        else
            macho_rebase_add(ctx, at, ctx->globals[g].address);
    }
    std::sort(ctx->fixups.begin(), ctx->fixups.end(),
              [](const MachoFixup &x, const MachoFixup &y) {
                  return x.address < y.address;
              });
    for (uint32_t k = 0; k < ctx->fixups.size(); k++) {
        if (ctx->fixups[k].address & 7)
            macho_error_report(
                ctx, "pointer fixup at 0x%llx is not 8-byte aligned",
                static_cast<unsigned long long>(ctx->fixups[k].address));
        if (ctx->fixups[k].import_index == MACHO_NONE &&
            (ctx->fixups[k].value < MACHO_IMAGE_BASE ||
             ctx->fixups[k].value - MACHO_IMAGE_BASE >= (1ull << 36)))
            macho_error_report(
                ctx, "pointer fixup target 0x%llx out of range",
                static_cast<unsigned long long>(ctx->fixups[k].value));
    }
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, 1);

    /* ---- __LINKEDIT ---- */
    common::Buffer le = {};
    /* chained fixups */
    uint64_t cf_off = 0;
    {
        common::Buffer cf = {};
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
            common::buffer_value_append<uint32_t>(&cf, 0);
        auto starts_off = static_cast<uint32_t>(cf.n);
        uint32_t seg_count = nsegs;
        common::buffer_value_append<uint32_t>(&cf, seg_count);
        size_t seginfo_at = cf.n;
        for (uint32_t i = 0; i < seg_count; i++)
            common::buffer_value_append<uint32_t>(&cf, 0);
        for (int s = ld::SegDataConst; s <= ld::SegData; s++) {
            if (!segpresent[static_cast<size_t>(s)])
                continue;
            uint64_t lo = segstart[s], hi = segend[s];
            uint32_t first = 0;
            while (first < ctx->fixups.size() &&
                   ctx->fixups[first].address < lo)
                first++;
            if (first == ctx->fixups.size() || ctx->fixups[first].address >= hi)
                continue;
            common::buffer_align(&cf, 4);
            auto info_off = static_cast<uint32_t>(cf.n - starts_off);
            memcpy(cf.p + seginfo_at + 4 * segidx[s], &info_off, 4);
            auto pages = static_cast<uint16_t>((hi - lo) / MACHO_PAGE_SIZE);
            uint32_t sz = 22 + 2 * pages;
            common::buffer_value_append<uint32_t>(&cf, sz);
            common::buffer_value_append<uint16_t>(
                &cf, static_cast<uint16_t>(MACHO_PAGE_SIZE));
            common::buffer_value_append<uint16_t>(
                &cf, 6); /* DYLD_CHAINED_PTR_64_OFFSET */
            common::buffer_value_append<uint64_t>(&cf, lo - MACHO_IMAGE_BASE);
            common::buffer_value_append<uint32_t>(&cf, 0);
            common::buffer_value_append<uint16_t>(&cf, pages);
            for (uint16_t p = 0; p < pages; p++) {
                uint16_t st = 0xffff;
                for (uint32_t k = first;
                     k < ctx->fixups.size() && ctx->fixups[k].address < hi; k++)
                    if ((ctx->fixups[k].address - lo) / MACHO_PAGE_SIZE == p) {
                        st = static_cast<uint16_t>(
                            (ctx->fixups[k].address - lo) % MACHO_PAGE_SIZE);
                        break;
                    }
                common::buffer_value_append<uint16_t>(&cf, st);
            }
        }
        common::buffer_align(&cf, 4);
        auto imports_off = static_cast<uint32_t>(cf.n);
        common::Buffer names = {};
        common::buffer_append(&names, "", 1);
        for (uint32_t i = 0; i < ctx->imports.size(); i++) {
            auto no = static_cast<uint32_t>(names.n);
            common::buffer_append(&names, ctx->globals[ctx->imports[i]].name,
                                  strlen(ctx->globals[ctx->imports[i]].name) +
                                      1);
            const MachoGlobalSymbol &import = ctx->globals[ctx->imports[i]];
            uint32_t weak_import = 0;
            if (!import.strong_reference &&
                !macho_library_exporting(ctx, import.name))
                weak_import = 1u << 8;
            /* (a weak import that nothing exports: looked for in libSystem) */
            uint32_t ordinal =
                std::max(macho_library_exporting(ctx, import.name), 1u);
            common::buffer_value_append<uint32_t>(&cf, ordinal | weak_import |
                                                           no << 9);
        }
        auto symbols_off = static_cast<uint32_t>(cf.n);
        common::buffer_append(&cf, names.p, names.n);
        common::buffer_release(&names);
        common::buffer_align(&cf, 8);
        std::array<uint32_t, 7> hdr = {
            0, starts_off, imports_off, symbols_off, ctx->imports.size(), 1, 0};
        memcpy(cf.p, hdr.data(), sizeof hdr);
        cf_off = le.n;
        common::buffer_append(&le, cf.p, cf.n);
        common::buffer_release(&cf);
    }
    uint64_t cf_size = le.n - cf_off;
    /* exports trie: __mh_execute_header at offset 0 */
    uint64_t ex_off = le.n;
    {
        static constexpr char nm[] = "__mh_execute_header";
        std::array<uint8_t, 2 + sizeof nm + 1> root{};
        root[0] = 0;
        root[1] = 1;
        memcpy(root.data() + 2, nm, sizeof nm);
        root[2 + sizeof nm] = static_cast<uint8_t>(
            2 + sizeof nm + 1); /* child offset (uleb, < 128) */
        common::buffer_append(&le, root.data(), sizeof root);
        std::array<uint8_t, 4> child = {
            2, 0, 0, 0}; /* terminal: flags 0, address 0; no children */
        common::buffer_append(&le, child.data(), sizeof child);
        common::buffer_align(&le, 8);
    }
    uint64_t ex_size = le.n - ex_off;

    /* symbol table: locals, external definitions, imports */
    common::vector<MachoOutputSymbol> syms;
    uint32_t nlocal = 0, nextdef = 0, nundef = 0;
    uint32_t *sorted = static_cast<uint32_t *>(ctx->memory.allocate_zeroed(
                 (ctx->globals.size() + 1) * sizeof(uint32_t))),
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
            syms.push_back(VCC_LITERAL(MachoOutputSymbol, nm,
                                       macho_local_symbol_address(ctx, o, i),
                                       ld::NSect,
                                       (uint8_t)macho_section_index_find(
                                           o->output_sections[s], order, nord),
                                       0));
            nlocal++;
        }
    }
    syms.push_back(VCC_LITERAL(MachoOutputSymbol, "__mh_execute_header",
                               MACHO_IMAGE_BASE, ld::NSect | ld::NExt, 1,
                               0x10));
    nextdef++;
    for (uint32_t g = 0; g < ctx->globals.size(); g++)
        if ((ctx->globals[g].object != MACHO_NONE && !ctx->globals[g].local) ||
            ctx->globals[g].common)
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
        syms.push_back(VCC_LITERAL(
            MachoOutputSymbol, x->name, x->address, ld::NSect | ld::NExt,
            (uint8_t)(osi == MACHO_NONE
                          ? 0
                          : macho_section_index_find(osi, order, nord)),
            0));
        nextdef++;
    }
    /* "__mh_execute_header" sorts before user names in strcmp order only by chance: keep ld64's sort */
    {
        MachoOutputSymbol *e = syms.data() + nlocal;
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
    for (auto import : ctx->imports)
        sorted[ns++] = import;
    macho_global_ids_sort_by_name(ctx, sorted, ns);
    for (uint32_t k = 0; k < ns; k++) {
        const char *name = ctx->globals[sorted[k]].name;
        uint32_t ordinal = std::max(macho_library_exporting(ctx, name), 1u);
        syms.push_back({.name = name,
                        .address = 0,
                        .type = ld::NUndf | ld::NExt,
                        .section = 0,
                        .description = static_cast<uint16_t>(ordinal << 8)});
        ctx->globals[sorted[k]].common_alignment =
            syms.size() - 1; /* reused: symbol index of the import */
        nundef++;
    }
    common::Buffer strt = {};
    common::buffer_append(&strt, " ", 2);
    common::buffer_align(&le, 8);
    uint64_t sym_off = le.n;
    for (const auto &sym : syms) {
        MachoNlist n = {.string_index = static_cast<uint32_t>(strt.n),
                        .type = sym.type,
                        .section_number = sym.section,
                        .description = sym.description,
                        .value = sym.address};
        common::buffer_append(&strt, sym.name, strlen(sym.name) + 1);
        common::buffer_append(&le, &n, sizeof n);
    }
    /* indirect symbols: __stubs then __got */
    uint64_t ind_off = le.n;
    for (uint32_t k = 0; k < ctx->stub_globals.size(); k++)
        common::buffer_value_append<uint32_t>(
            &le, ctx->globals[ctx->stub_globals[k]].common_alignment);
    for (uint32_t k = 0; k < ctx->got_globals.size(); k++)
        common::buffer_value_append<uint32_t>(
            &le, ctx->globals[ctx->got_globals[k]].import_index != MACHO_NONE
                     ? ctx->globals[ctx->got_globals[k]].common_alignment
                     : 0x80000000u);
    uint32_t nind = ctx->stub_globals.size() + ctx->got_globals.size();
    common::buffer_align(&le, 8); /* dyld wants the string pool 8-aligned */
    uint64_t str_off = le.n;
    common::buffer_align(&strt, 8);
    common::buffer_append(&le, strt.p, strt.n);
    common::buffer_release(&strt);
    uint64_t str_size = le.n - str_off;
    common::buffer_align(&le, 16);
    uint64_t sig_off = le.n;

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
    auto *img = static_cast<uint8_t *>(ctx->memory.allocate_zeroed(filesize));
    common::Buffer lc = {};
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
        common::buffer_append(&lc, mh.data(), sizeof mh);
    }
#define MACHO_SEGMENT_COMMAND_WRITE(name, vmaddr, vmsize, fo, fs, maxp, initp, \
                                    nsec, fl)                                  \
    do {                                                                       \
        char sn[16] = {0};                                                     \
        strncpy(sn, name, 16);                                                 \
        common::buffer_value_append<uint32_t>(&lc, ld::LcSegment64);           \
        common::buffer_value_append<uint32_t>(&lc, 72 + 80 * (nsec));          \
        common::buffer_append(&lc, sn, 16);                                    \
        common::buffer_value_append<uint64_t>(&lc, vmaddr);                    \
        common::buffer_value_append<uint64_t>(&lc, vmsize);                    \
        common::buffer_value_append<uint64_t>(&lc, fo);                        \
        common::buffer_value_append<uint64_t>(&lc, fs);                        \
        common::buffer_value_append<uint32_t>(&lc, maxp);                      \
        common::buffer_value_append<uint32_t>(&lc, initp);                     \
        common::buffer_value_append<uint32_t>(&lc, nsec);                      \
        common::buffer_value_append<uint32_t>(&lc, fl);                        \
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
            common::buffer_append(&lc, os->name, 16);
            common::buffer_append(&lc, os->segment_name, 16);
            common::buffer_value_append<uint64_t>(&lc, os->address);
            common::buffer_value_append<uint64_t>(&lc, os->size);
            common::buffer_value_append<uint32_t>(
                &lc, static_cast<uint32_t>(os->file_offset));
            uint32_t al = 0;
            while ((1u << al) < os->align)
                al++;
            common::buffer_value_append<uint32_t>(&lc, al);
            common::buffer_value_append<uint32_t>(&lc, 0);
            common::buffer_value_append<uint32_t>(&lc, 0);
            common::buffer_value_append<uint32_t>(&lc, os->flags);
            uint32_t selected_2 = 0;
            if (entry == ctx->stubs_section) {
                selected_2 = 0;
            } else if (entry == ctx->got_section) {
                selected_2 = ctx->stub_globals.size();
            } else {
                selected_2 = 0;
            }
            common::buffer_value_append<uint32_t>(&lc, selected_2);
            uint32_t selected_3 = 0;
            if (entry == ctx->stubs_section) {
                selected_3 = 12;
            } else {
                selected_3 = 0;
            }
            common::buffer_value_append<uint32_t>(&lc, selected_3);
            common::buffer_value_append<uint32_t>(&lc, 0);
        }
    }
    MACHO_SEGMENT_COMMAND_WRITE(
        "__LINKEDIT", segstart[ld::SegLinkedit],
        common::align_up_power(le_size, MACHO_PAGE_SIZE),
        segfile[ld::SegLinkedit], le_size, 1, 1, 0, 0);
    common::buffer_value_append<uint32_t>(&lc, ld::LcDyldChainedFixups);
    common::buffer_value_append<uint32_t>(&lc, 16);
    common::buffer_value_append<uint32_t>(
        &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + cf_off));
    common::buffer_value_append<uint32_t>(&lc, static_cast<uint32_t>(cf_size));
    common::buffer_value_append<uint32_t>(&lc, ld::LcDyldExportsTrie);
    common::buffer_value_append<uint32_t>(&lc, 16);
    common::buffer_value_append<uint32_t>(
        &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + ex_off));
    common::buffer_value_append<uint32_t>(&lc, static_cast<uint32_t>(ex_size));
    common::buffer_value_append<uint32_t>(&lc, ld::LcSymtab);
    common::buffer_value_append<uint32_t>(&lc, 24);
    common::buffer_value_append<uint32_t>(
        &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + sym_off));
    common::buffer_value_append<uint32_t>(&lc, syms.size());
    common::buffer_value_append<uint32_t>(
        &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + str_off));
    common::buffer_value_append<uint32_t>(&lc, static_cast<uint32_t>(str_size));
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
        common::buffer_append(&lc, d.data(), sizeof d);
        common::buffer_value_append<uint32_t>(&lc, 0);
        common::buffer_value_append<uint32_t>(&lc, 0);
    }
    {
        size_t at = lc.n;
        common::buffer_value_append<uint32_t>(&lc, ld::LcLoadDylinker);
        common::buffer_value_append<uint32_t>(&lc, dylinker_sz);
        common::buffer_value_append<uint32_t>(&lc, 12);
        common::buffer_append(&lc, dylinker, strlen(dylinker) + 1);
        while (lc.n - at < dylinker_sz)
            common::buffer_append(&lc, "", 1);
    }
    size_t uuid_at = lc.n + 8;
    common::buffer_value_append<uint32_t>(&lc, ld::LcUuid);
    common::buffer_value_append<uint32_t>(&lc, 24);
    common::buffer_value_append<uint64_t>(&lc, 0);
    common::buffer_value_append<uint64_t>(&lc, 0);
    common::buffer_value_append<uint32_t>(&lc, ld::LcBuildVersion);
    common::buffer_value_append<uint32_t>(&lc, 24);
    common::buffer_value_append<uint32_t>(&lc, 1); /* macOS */
    uint32_t selected_4 = 0;
    if (minos) {
        selected_4 = minos;
    } else {
        selected_4 = 0x000b0000;
    }
    common::buffer_value_append<uint32_t>(&lc, selected_4);
    uint32_t selected_5 = 0;
    if (macho_sdk_version) {
        selected_5 = macho_sdk_version;
    } else {
        selected_5 = minos;
    }
    common::buffer_value_append<uint32_t>(&lc, selected_5);
    common::buffer_value_append<uint32_t>(&lc, 0);
    common::buffer_value_append<uint32_t>(&lc, ld::LcSourceVersion);
    common::buffer_value_append<uint32_t>(&lc, 16);
    common::buffer_value_append<uint64_t>(&lc, 0);
    common::buffer_value_append<uint32_t>(&lc, ld::LcMain);
    common::buffer_value_append<uint32_t>(&lc, 24);
    common::buffer_value_append<uint64_t>(&lc, ctx->globals[gmain].address -
                                                   MACHO_IMAGE_BASE);
    common::buffer_value_append<uint64_t>(&lc, 0);
    for (uint32_t i = 0; i < ctx->library_count; i++) {
        const MachoLibrary &library = macho_libraries[i];
        uint32_t size = macho_load_dylib_size(library);
        size_t at = lc.n;
        common::buffer_value_append<uint32_t>(&lc, ld::LcLoadDylib);
        common::buffer_value_append<uint32_t>(&lc, size);
        common::buffer_value_append<uint32_t>(&lc, 24);
        common::buffer_value_append<uint32_t>(&lc, 2);
        common::buffer_value_append<uint32_t>(
            &lc, macho_version_parse(library.version));
        common::buffer_value_append<uint32_t>(&lc, 0x10000);
        common::buffer_append(&lc, library.install,
                              strlen(library.install) + 1);
        while (lc.n - at < size)
            common::buffer_append(&lc, "", 1);
    }
    common::buffer_value_append<uint32_t>(&lc, ld::LcCodeSignature);
    common::buffer_value_append<uint32_t>(&lc, 16);
    common::buffer_value_append<uint32_t>(
        &lc, static_cast<uint32_t>(segfile[ld::SegLinkedit] + sig_off));
    common::buffer_value_append<uint32_t>(&lc, sig_size);
    if (lc.n != 32 + sizeofcmds)
        macho_error_report(ctx,
                           "internal: load commands are %zu bytes, expected %u",
                           lc.n, 32 + sizeofcmds);
    memcpy(img, lc.p, lc.n);
    common::buffer_release(&lc);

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
    for (uint32_t k = 0; k < ctx->stub_globals.size(); k++) {
        uint8_t *p = img +
                     ctx->output_sections[ctx->stubs_section].file_offset +
                     12ull * k;
        uint64_t p_value = ctx->output_sections[ctx->stubs_section].address +
                           12ull * k,
                 s_value = ctx->output_sections[ctx->got_section].address +
                           8ull * ctx->globals[ctx->stub_globals[k]].got_slot;
        vbytes_store_u32(p, 0x90000010u);
        macho_page21_store(ctx, p, s_value, p_value, "<stubs>");
        vbytes_store_u32(
            p + 4, 0xf9400210u | static_cast<uint32_t>((s_value & 0xfff) >> 3)
                                     << 10);
        vbytes_store_u32(p + 8, 0xd61f0200u);
    }
    macho_relocations_process(ctx, 1, img);
    macho_unwind_write(ctx, img);
    /* chained fixup words */
    for (uint32_t k = 0; k < ctx->fixups.size(); k++) {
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
        if (k + 1 < ctx->fixups.size() &&
            (ctx->fixups[k + 1].address - MACHO_IMAGE_BASE) / MACHO_PAGE_SIZE ==
                (f->address - MACHO_IMAGE_BASE) / MACHO_PAGE_SIZE) {
            uint64_t d = (ctx->fixups[k + 1].address - f->address) / 4;
            next = d;
        }
        uint64_t w = 0;
        if (f->import_index != MACHO_NONE)
            w = 1ull << 63 | next << 51 | uint64_t{f->high} << 24 |
                f->import_index;
        else
            w = next << 51 | uint64_t{f->high} << 36 |
                ((f->value - MACHO_IMAGE_BASE) & ((1ull << 36) - 1));
        vbytes_store_u64(img + ctx->output_sections[osi].file_offset +
                             (f->address - ctx->output_sections[osi].address),
                         w);
    }
    memcpy(img + segfile[ld::SegLinkedit], le.p, le.n);
    common::buffer_release(&le);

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
        vbytes_store_u32_be(sg, 0xfade0cc0);
        vbytes_store_u32_be(sg + 4, sig_size);
        vbytes_store_u32_be(sg + 8, 1);
        vbytes_store_u32_be(sg + 12, 0); /* CSSLOT_CODEDIRECTORY */
        vbytes_store_u32_be(sg + 16, 20);
        uint8_t *cd = sg + 20;
        uint32_t idlen = static_cast<uint32_t>(strlen(ident)) + 1;
        vbytes_store_u32_be(cd, 0xfade0c02);
        vbytes_store_u32_be(cd + 4, cd_size);
        vbytes_store_u32_be(cd + 8, 0x20400);
        vbytes_store_u32_be(cd + 12, 0x20002); /* CS_ADHOC | CS_LINKER_SIGNED */
        vbytes_store_u32_be(cd + 16, 88 + idlen); /* hashOffset */
        vbytes_store_u32_be(cd + 20, 88);         /* identOffset */
        vbytes_store_u32_be(cd + 24, 0);          /* nSpecialSlots */
        vbytes_store_u32_be(cd + 28, nslots);
        vbytes_store_u32_be(cd + 32, static_cast<uint32_t>(code_limit));
        cd[36] = 32;                                        /* hashSize */
        cd[37] = 2;                                         /* SHA-256 */
        cd[38] = 0;                                         /* platform */
        cd[39] = 12;                                        /* 4 KiB pages */
        vbytes_store_u32_be(cd + 40, 0);                    /* spare2 */
        vbytes_store_u32_be(cd + 44, 0);                    /* scatterOffset */
        vbytes_store_u32_be(cd + 48, 0);                    /* teamOffset */
        vbytes_store_u32_be(cd + 52, 0);                    /* spare3 */
        vbytes_store_u64_be(cd + 56, 0);                    /* codeLimit64 */
        vbytes_store_u64_be(cd + 64, segfile[ld::SegText]); /* execSegBase */
        vbytes_store_u64_be(cd + 72, segfilesz[ld::SegText]); /* execSegLimit */
        vbytes_store_u64_be(cd + 80, 1); /* CS_EXECSEG_MAIN_BINARY */
        memcpy(cd + 88, ident, idlen);
        uint8_t *h = cd + 88 + idlen;
        for (uint32_t p = 0; p < nslots; p++) {
            uint64_t b = static_cast<uint64_t>(p) * 4096,
                     n = code_limit - b < 4096 ? code_limit - b : 4096;
            common::digest_sha256(img + b, n, h + 32 * p);
        }
    }
    syms.release();
    if (std::atomic_load(&ctx->diagnostics.error_count)) {
        return macho_link_finish(ctx, 1);
    }

    /* write: a fresh file (a running binary must not be overwritten in place) */
    {
        std::array<char, 4096> tmp{};
        const bool in_place = port::path_is_special_at(dirfd, out);
        if (in_place)
            snprintf(tmp.data(), sizeof tmp, "%s", out);
        else
            snprintf(tmp.data(), sizeof tmp, "%s.vld-tmp.%d", out,
                     port::process_id());
        int fd = port::file_create_at(dirfd, tmp.data(), 0777);
        if (fd < 0) {
            macho_error_report(ctx, "cannot create %s: %s", tmp.data(),
                               strerror(errno));
            return macho_link_finish(ctx, 1);
        }
        bool written = port::file_write_all(fd, img, filesize);
        if (!written)
            macho_error_report(ctx, "cannot write %s: %s", tmp.data(),
                               strerror(errno));
        port::file_close(fd);
        if (in_place)
            return macho_link_finish(ctx, !written);
        if (!written || port::path_rename_at(dirfd, tmp.data(), out)) {
            if (written)
                macho_error_report(ctx, "cannot rename to %s: %s", out,
                                   strerror(errno));
            port::path_remove_at(dirfd, tmp.data());
            return macho_link_finish(ctx, 1);
        }
    }
    return macho_link_finish(ctx, 0);
}

} // namespace ld
