/*
 * vlink for macOS: arm64 Mach-O MH_OBJECT files -> a program (MH_EXECUTE), a
 * dynamic library (-dylib) or a bundle (-bundle) for dyld, without ld64.  ld_main() hands a link here when its first input is
 * Mach-O or -arch names one; `v++ x.cpp -o x` links by it
 * (driver/link-darwin.cpp).  No -r.
 *
 * What it reads:
 *   - inputs: MH_OBJECT arm64 objects; sections __TEXT,* and __DATA,*
 *     (zerofill included); debug sections stay in the objects, which the
 *     symbol table names for lldb and dsymutil (macho-debug-map.h), and of
 *     __LD's the compact unwind information becomes __TEXT,__unwind_info;
 *   - relocations: UNSIGNED (64-bit pointers), SUBTRACTOR with UNSIGNED
 *     (differences of 4 and 8 bytes), POINTER_TO_GOT, BRANCH26, PAGE21,
 *     PAGEOFF12, GOT_LOAD_PAGE21/PAGEOFF12, ADDEND; always extern (macho.c
 *     relocates against symbols);
 *   - libraries (macho-library.cpp): .tbd files and dylibs, by -lNAME, -L,
 *     -framework and -F or by path, and static archives; an undefined symbol
 *     must be exported by one of them (-lc -lm -lpthread -ldl -lSystem are
 *     all libSystem, -lc++ brings libc++abi).
 *
 * Output, in ld64's arrangement: __PAGEZERO, __TEXT (headers, __text,
 * __stubs, constant sections), __DATA_CONST (__got), __DATA, __LINKEDIT
 * (chained fixups in DYLD_CHAINED_PTR_64_OFFSET, the
 * exports trie, symbol table, indirect symbols, ad-hoc linker
 * signature: SHA-256 per 4 KiB page as codesign -s - would).  Calls to
 * imports go through 12-byte stubs that load the import's __got slot; GOT
 * loads of symbols defined in the link are relaxed to ADRP+ADD, as ld64
 * does, so local data needs no rebase.
 *
 * A dynamic library or bundle is at address 0 and has no __PAGEZERO, entry
 * point or dynamic linker.  The weak definitions it exports (C++'s inline
 * functions, vtables, type_info) it uses through slots that dyld binds by
 * weak lookup, so that all images of a process use the same one.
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
#include "ld/link-host.h"
#include "ld/link-options.h"
#include "macho-debug-map.h"
#include "macho-exports.h"
#include "macho-library.h"
#include "unwind-info.h"
#include "common/digest.h"
#include "common/hash-table.h"
#include "common/vector.h"

#include <errno.h>
#include <limits.h>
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
constexpr auto MACHO_PROGRAM_BASE = 0x100000000ull; /* a library is at 0 */
constexpr auto MACHO_PAGE_SIZE = 0x4000ull;

namespace ld
{

static constexpr uint32_t MhMagic64 = 0xfeedfacf, CpuArm64 = 0x0100000c,
                          MhObject = 1, MhExecute = 2, MhDylib = 6,
                          MhBundle = 8, MhDylibStub = 9, MhNoUndefs = 0x1,
                          MhDyldLink = 0x4, MhTwoLevel = 0x80,
                          MhWeakDefines = 0x8000, MhBindsToWeak = 0x10000,
                          MhNoReexportedDylibs = 0x100000, MhPie = 0x200000,
                          MhHasTlvDescriptors = 0x800000, LcSegment64 = 0x19,
                          LcSymtab = 2, LcDysymtab = 0xb, LcLoadDylib = 0xc,
                          LcIdDylib = 0xd, LcLoadDylinker = 0xe, LcUuid = 0x1b,
                          LcCodeSignature = 0x1d, LcBuildVersion = 0x32,
                          LcMain = 0x80000028, LcRpath = 0x8000001c,
                          LcDyldExportsTrie = 0x80000033,
                          LcDyldChainedFixups = 0x80000034,
                          LcSourceVersion = 0x2a, NExt = 1,
                          NPrivateExternal = 0x10, NType = 0xe, NUndf = 0,
                          NAbs = 2, NSect = 0xe, NStab = 0xe0, NWeakRef = 0x40,
                          NWeakDef = 0x80, SZerofill = 1,
                          SNonLazySymbolPointers = 6, SSymbolStubs = 8,
                          SGbZerofill = 0xc, SThreadLocalRegular = 0x11,
                          SThreadLocalZerofill = 0x12,
                          SThreadLocalVariables = 0x13,
                          SAttrPureInstructions = 0x80000000,
                          SAttrSomeInstructions = 0x400,
                          SAttrDebug = 0x02000000, RUnsigned = 0,
                          RSubtractor = 1, RBranch26 = 2, RPage21 = 3,
                          RPageoff12 = 4, RGotPage21 = 5, RGotPageoff12 = 6,
                          RPointerToGot = 7, RTlvpPage21 = 8,
                          RTlvpPageoff12 = 9, RAddend = 10;

struct MachoSectionHeader {
    std::array<char, 16> section_name;
    std::array<char, 16> segment_name;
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
    /* for the debug map: when the file was written, in seconds; the member of
       the archive `path` it is, or null */
    int64_t modified;
    const char *member;
    size_t member_length;
};

/* BIND_SPECIAL_DYLIB_*: where dyld looks for an import that is of no one library */
constexpr int OrdinalMainExecutable = -1;
constexpr int OrdinalFlatLookup = -2; /* every image */
constexpr int OrdinalWeakLookup =
    -3; /* the first image with a weak definition */

static constexpr int SegText = 0, SegDataConst = 1, SegData = 2,
                     SegLinkedit = 3, MachoSegmentCount = 4;
struct MachoOutputSection {
    std::array<char, 16> segment_name;
    std::array<char, 16> name;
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
    /* a weak definition that a library exports: dyld makes all images use one,
       so references go through a slot dyld fills, as an import's do */
    bool coalesced;
    bool exported;
    bool boundary; /* section$start$SEGMENT$SECTION and its like */
    bool
        strong_reference; /* some object references it without weak_reference */
    uint64_t common_size; /* common: size */
    uint32_t common_alignment;
    uint32_t import_index;           /* index in imports, or MACHO_NONE */
    uint32_t got_slot, stub_slot;    /* slots, or MACHO_NONE */
    uint32_t first_reference_object; /* first referencing object */
    uint32_t symbol_index;           /* in the output's symbol table */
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
 * macho_context_destroy.  The libraries it links are process-wide
 * (macho-library.h).
 */
struct MachoContext {
    ld::Diagnostics
        diagnostics; /* at most 20 errors, without lld's announcement */
    const ld::LinkHost *host;
    common::BlockArena<size_t{1} << 20> memory;
    MachoObject *objects;
    uint32_t object_count;
    uint32_t
        object_capacity; /* (the inputs and the members all the archives may add) */
    common::vector<MachoOutputSection> output_sections;
    const char *runtime_archive;                    /* libvcc.a, or null */
    const char *sdk_root;                           /* -syslibroot */
    uint32_t sdk_version;                           /* 0: not known */
    common::vector<const MachoLibrary *> libraries; /* libSystem first */
    uint32_t file_type; /* MhExecute, MhDylib or MhBundle */
    uint64_t image_base;
    const char *install_name; /* a library's; null: its path */
    uint32_t library_version, compatibility_version;
    const MachoLibrary
        *bundle_loader; /* the program a bundle is for, or null */
    bool
        dynamic_lookup; /* -undefined dynamic_lookup: dyld finds what nothing defines */
    common::vector<const char *> dynamic_names; /* -U: of these */
    bool strip_debug;                           /* -S: no debug map */
    uint32_t header_padding;                    /* for install_name_tool */
    bool pads_install_names;
    /* patterns of names; when there are any of the first, only those */
    common::vector<const char *> exported_names, unexported_names;
    common::vector<const char *> library_directories, framework_directories;
    common::vector<const char *> rpaths;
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
    va_list ap{};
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
        if (!strncmp(ctx->output_sections[i].segment_name.data(), seg, 16) &&
            !strncmp(ctx->output_sections[i].name.data(), name, 16))
            return i;
    MachoOutputSection added{};
    MachoOutputSection *o = &added;
    strncpy(o->segment_name.data(), seg, 16);
    strncpy(o->name.data(), name, 16);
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

/* ---------------- libraries ---------------- */

/* where -syslibroot does not say */
static const char *macho_sdk_root_find()
{
    const char *s = getenv("SDKROOT");
    if (s && *s) {
        return s;
    }
    return "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk";
}

/* the library at PATH among the link's, once by its install name; false (with
   the error reported) when it cannot be read */
static bool macho_library_add(MachoContext *ctx, const char *path)
{
    const char *why = "";
    const MachoLibrary *library =
        ld::macho_library_open(ctx->sdk_root, path, &why);
    if (!library) {
        macho_error_report(ctx, "cannot read %s: %s", path, why);
        ld::input_note(ctx->host, port::CURRENT_DIR, path);
        return false;
    }
    ld::input_note(ctx->host, port::CURRENT_DIR, path);
    for (const MachoLibrary *one : ctx->libraries)
        if (!strcmp(one->install, library->install))
            return true;
    ctx->libraries.push_back(library);
    return true;
}

/* DIRECTORY/PREFIX NAME SUFFIX, when there is such a file */
static const char *macho_file_in(MachoContext *ctx, const char *directory,
                                 const char *prefix, const char *name,
                                 const char *suffix)
{
    size_t size =
        strlen(directory) + strlen(prefix) + strlen(name) + strlen(suffix) + 2;
    char *path = static_cast<char *>(ctx->memory.allocate_zeroed(size));
    snprintf(path, size, "%s/%s%s%s", directory, prefix, name, suffix);
    if (!ld::input_is_there(ctx->host, port::CURRENT_DIR, path))
        return nullptr;
    return path;
}

/* -lNAME: a stub, a dynamic library or an archive, in that order in each
   directory, as ld64 looks; an archive is an input */
static void macho_library_find(MachoContext *ctx, const char *name,
                               common::vector<const char *> *archives)
{
    /* (parts of libSystem and libc++ on every macOS) */
    static constexpr std::array system{"System", "System.B", "c",
                                       "m",      "pthread",  "dl"};
    for (const char *part : system)
        if (!strcmp(name, part))
            return;
    if (!strcmp(name, "c++") || !strcmp(name, "c++abi")) {
        const char *path =
            macho_file_in(ctx, ctx->sdk_root, "usr/lib/", "libc++", ".tbd");
        if (path)
            macho_library_add(ctx, path);
        else
            macho_error_report(ctx, "library -l%s: no libc++.tbd in %s", name,
                               ctx->sdk_root);
        return;
    }
    for (const char *directory : ctx->library_directories)
        for (const char *suffix : {".tbd", ".dylib", ".a"}) {
            const char *path =
                macho_file_in(ctx, directory, "lib", name, suffix);
            if (!path)
                continue;
            if (!strcmp(suffix, ".a"))
                archives->push_back(path);
            else
                macho_library_add(ctx, path);
            return;
        }
    macho_error_report(ctx, "library -l%s not found", name);
}

static void macho_framework_find(MachoContext *ctx, const char *name)
{
    size_t size = 2 * strlen(name) + sizeof(".framework/");
    char *inside = static_cast<char *>(ctx->memory.allocate_zeroed(size));
    snprintf(inside, size, "%s.framework/%s", name, name);
    for (const char *directory : ctx->framework_directories)
        for (const char *suffix : {".tbd", ""}) {
            const char *path =
                macho_file_in(ctx, directory, "", inside, suffix);
            if (!path)
                continue;
            macho_library_add(ctx, path);
            return;
        }
    macho_error_report(ctx, "framework %s not found", name);
}

/* the ordinal (from 1) of the link's library that exports a name; 0: none.
   libSystem is every link's last library, whatever its number */
static uint32_t macho_library_exporting(const MachoContext *ctx,
                                        const char *name)
{
    common::StringKey key = macho_name_key(name);
    for (uint32_t i = 1; i < ctx->libraries.size(); i++)
        if (ctx->libraries[i]->exports.contains(key))
            return i + 1;
    if (!ctx->libraries.empty() && ctx->libraries[0]->exports.contains(key))
        return 1;
    return 0;
}

/* a name no library of the link exports, which dyld is to find all the same */
static bool macho_found_at_run_time(const MachoContext *ctx, const char *name)
{
    if (ctx->dynamic_lookup ||
        (ctx->bundle_loader &&
         ctx->bundle_loader->exports.contains(macho_name_key(name))))
        return true;
    return std::ranges::any_of(ctx->dynamic_names, [&](const char *one) {
        return !strcmp(one, name);
    });
}

/* where dyld looks for an import: a library's ordinal, or Ordinal* */
static int macho_import_ordinal(const MachoContext *ctx,
                                const MachoGlobalSymbol &g)
{
    common::StringKey key = macho_name_key(g.name);
    if (g.coalesced)
        return OrdinalWeakLookup;
    if (uint32_t library = macho_library_exporting(ctx, g.name)) {
        if (ctx->libraries[library - 1]->weak_exports.contains(key))
            return OrdinalWeakLookup;
        return static_cast<int>(library);
    }
    if (ctx->bundle_loader && ctx->bundle_loader->exports.contains(key))
        return OrdinalMainExecutable;
    if (macho_found_at_run_time(ctx, g.name))
        return OrdinalFlatLookup;
    /* (a weak import that nothing exports: looked for in libSystem) */
    return 1;
}

/* NAME fits PATTERN: '*' any characters, '?' one */
static bool macho_name_matches(const char *pattern, const char *name)
{
    const char *star = nullptr, *again = nullptr;
    while (*name) {
        if (*pattern == '*') {
            star = ++pattern;
            again = name;
        } else if (*pattern == '?' || *pattern == *name) {
            pattern++;
            name++;
        } else if (star) {
            pattern = star;
            name = ++again;
        } else {
            return false;
        }
    }
    while (*pattern == '*')
        pattern++;
    return !*pattern;
}

/* whether other images may use a definition of the name */
static bool macho_is_exported(const MachoContext *ctx, const char *name)
{
    auto fits = [&](const char *pattern) {
        return macho_name_matches(pattern, name);
    };
    if (std::ranges::any_of(ctx->unexported_names, fits))
        return false;
    return ctx->exported_names.empty() ||
           std::ranges::any_of(ctx->exported_names, fits);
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
            o->string_table = common::object_at<const char>(b) + stroff;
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
                               x->section_name.data());
            return false;
        }
        if (static_cast<uint64_t>(x->relocations_offset) +
                static_cast<uint64_t>(x->relocation_count) * 8 >
            o->size) {
            macho_error_report(ctx, "%s: relocations of %.16s out of range",
                               o->path, x->section_name.data());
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
        if (ctx->globals[g].coalesced)
            macho_import_index(ctx, g);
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
    bool is_import; /* or coalesced: bound by dyld, but with an address too */
    bool coalesced;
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
    t->is_import = t->coalesced = false;
    t->global = o->global_ids[symi];
    if (t->global == MACHO_NONE) {
        t->address = macho_local_symbol_address(ctx, o, symi);
        return true;
    }
    MachoGlobalSymbol *g = &ctx->globals[t->global];
    t->coalesced = g->coalesced;
    t->is_import = g->coalesced || g->import_index != MACHO_NONE;
    if (t->is_import && !t->coalesced)
        return true;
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
    common::vbytes_store_u32(loc, ins | static_cast<uint32_t>(d & 3) << 29 |
                                      static_cast<uint32_t>((d >> 2) & 0x7ffff)
                                          << 5);
}
static void macho_lo12_store(uint8_t *loc, uint64_t s)
{
    uint32_t ins = macho_u32_load(loc);
    int sh = macho_load_store_scale(ins);
    uint32_t imm = static_cast<uint32_t>(s & 0xfff) >> sh;
    common::vbytes_store_u32(loc, (ins & ~(0xfffu << 10)) | imm << 10);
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
    if ((t.is_import && !t.coalesced) || (len != 2 && len != 3)) {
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
    common::vbytes_store_u32(loc, static_cast<uint32_t>(value));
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
                                       o->path, x->section_name.data());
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
                    if (t.is_import && !t.coalesced)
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
                            o->path, x->section_name.data());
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
                    /* (what a bind cannot add is of this image's definition) */
                    if (t.coalesced && (inplace < 0 || inplace > 255))
                        t.is_import = false;
                    if (!pass) {
                        if (t.is_import)
                            macho_bind_add(ctx, p,
                                           macho_import_index(ctx, t.global),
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
                    common::vbytes_store_u32(
                        loc, (macho_u32_load(loc) & 0xfc000000u) |
                                 (static_cast<uint32_t>(d >> 2) & 0x03ffffffu));
                    break;
                }
                case ld::RPage21:
                case ld::RPageoff12:
                    if (t.is_import && !t.coalesced) {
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
                    /* TLVP_LOAD_{PAGE21,PAGEOFF12}: loads the address of the
                     * variable's descriptor from a slot.  For a variable of
                     * this image ld64 relaxes the PAGEOFF12 LDR into an ADD,
                     * just as it does for GOT_LOAD_PAGEOFF12 of a non-imported
                     * symbol: x0 ends up holding &__thread_vars entry, not
                     * the 8 bytes stored there; another image's descriptor
                     * has a slot of the GOT */
                    if (t.is_import) {
                        uint32_t slot = macho_got_slot_index(ctx, t.global);
                        if (!pass)
                            break;
                        uint64_t at =
                            ctx->output_sections[ctx->got_section].address +
                            8ull * slot;
                        if (type == ld::RTlvpPage21)
                            macho_page21_store(ctx, loc, at, p, o->path);
                        else
                            macho_lo12_store(loc, at);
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
                        common::vbytes_store_u32(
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
                            common::vbytes_store_u32(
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
                    common::vbytes_store_u32(
                        loc, static_cast<uint32_t>(
                                 entry - p + static_cast<uint64_t>(a_value) +
                                 static_cast<uint64_t>(int64_t{in_place})));
                    break;
                }
                default:
                    if (!pass)
                        macho_error_report(
                            ctx, "%s: unsupported relocation type %u in %.16s",
                            o->path, type, x->section_name.data());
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
        if (strncmp(x->section_name.data(), "__eh_frame", 16) != 0)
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
        if (strncmp(x->segment_name.data(), "__LD", 16) != 0 ||
            strncmp(x->section_name.data(), "__compact_unwind", 16) != 0)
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
        o.section_offsets[input] + offset - ctx->image_base);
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
            8ull * ctx->globals[global].got_slot - ctx->image_base));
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

/* ld64's names for the bounds of a part of the image:
   section$start$SEGMENT$SECTION, section$end$..., segment$start$SEGMENT and
   segment$end$... */
struct MachoBoundary {
    const char *segment; /* null: another name */
    const char *section; /* null: the whole segment */
    size_t segment_length;
    bool end;
};

static MachoBoundary macho_boundary_parse(const char *name)
{
    static constexpr std::array prefixes{"section$start$", "section$end$",
                                         "segment$start$", "segment$end$"};
    for (size_t i = 0; i < prefixes.size(); i++) {
        size_t n = strlen(prefixes[i]);
        if (strncmp(name, prefixes[i], n))
            continue;
        MachoBoundary found{.segment = name + n,
                            .section = nullptr,
                            .segment_length = strlen(name + n),
                            .end = i % 2 == 1};
        if (i >= 2)
            return found;
        const char *separator = strchr(name + n, '$');
        if (!separator)
            break;
        found.segment_length = static_cast<size_t>(separator - (name + n));
        found.section = separator + 1;
        return found;
    }
    return {};
}

/* the address a boundary's name stands for, after the layout; both bounds of a
   section the image has not are its segment's start, or the image's */
static uint64_t macho_boundary_address(const MachoContext *ctx,
                                       const char *name)
{
    MachoBoundary boundary = macho_boundary_parse(name);
    uint64_t low = UINT64_MAX, high = 0;
    uint64_t segment_low = UINT64_MAX;
    for (const MachoOutputSection &os : ctx->output_sections) {
        if (!os.size ||
            strnlen(os.segment_name.data(), 16) != boundary.segment_length ||
            strncmp(os.segment_name.data(), boundary.segment,
                    boundary.segment_length))
            continue;
        common::keep_min(segment_low, os.address);
        if (boundary.section && strncmp(os.name.data(), boundary.section, 16))
            continue;
        common::keep_min(low, os.address);
        common::keep_max(high, os.address + os.size);
    }
    if (low != UINT64_MAX && boundary.end)
        return high;
    if (low != UINT64_MAX)
        return low;
    if (segment_low != UINT64_MAX)
        return segment_low;
    return ctx->image_base;
}

/* an LC_LOAD_DYLIB or LC_ID_DYLIB of a library, its name padded */
static uint32_t macho_dylib_command_size(const char *install)
{
    return static_cast<uint32_t>(
        common::align_up_power(24 + strlen(install) + 1, 8));
}

static void macho_dylib_command_append(common::Buffer *out, uint32_t command,
                                       const char *install, uint32_t version,
                                       uint32_t compatibility)
{
    uint32_t size = macho_dylib_command_size(install);
    size_t end = out->n + size;
    common::buffer_value_append<uint32_t>(out, command);
    common::buffer_value_append<uint32_t>(out, size);
    common::buffer_value_append<uint32_t>(out, 24); /* the name's offset */
    common::buffer_value_append<uint32_t>(out, 2);  /* a timestamp, ld64's */
    common::buffer_value_append<uint32_t>(out, version);
    common::buffer_value_append<uint32_t>(out, compatibility);
    common::buffer_append(out, install, strlen(install) + 1);
    while (out->n < end)
        common::buffer_append(out, "", 1);
}

static uint32_t macho_rpath_size(const char *path)
{
    return static_cast<uint32_t>(
        common::align_up_power(12 + strlen(path) + 1, 8));
}

struct MachoOutputSymbol {
    const char *name;
    uint64_t address;
    uint8_t type, section;
    uint16_t description;
};

/* ---------------- what the image exports ---------------- */

/* the name of the image's own header, which ld64 defines */
static const char *macho_header_name(const MachoContext *ctx)
{
    if (ctx->file_type == ld::MhDylib)
        return "__mh_dylib_header";
    if (ctx->file_type == ld::MhBundle)
        return "__mh_bundle_header";
    return "__mh_execute_header";
}

/* which definitions other images see; of those a library's weak ones are bound
   by dyld in the library too, so that all images use one (a program's own are
   the first dyld finds: it refers to them directly) */
static void macho_exports_mark(MachoContext *ctx)
{
    for (MachoGlobalSymbol &g : ctx->globals) {
        bool is_private = false;
        if (g.object != MACHO_NONE)
            is_private = ctx->objects[g.object].symbols[g.symbol].type &
                         ld::NPrivateExternal;
        else if (!g.common)
            continue;
        g.exported = !is_private && macho_is_exported(ctx, g.name);
        g.coalesced = g.exported && g.weak && ctx->file_type != ld::MhExecute;
    }
}

/* the exports trie; whether it has a weak definition */
static bool macho_exports_write(MachoContext *ctx, common::Buffer *out)
{
    common::vector<MachoExport> exports;
    bool weak = false;
    if (ctx->file_type == ld::MhExecute)
        exports.push_back(
            {.name = macho_header_name(ctx), .address = 0, .flags = 0});
    for (const MachoGlobalSymbol &g : ctx->globals) {
        if (!g.exported)
            continue;
        MachoExport one{
            .name = g.name, .address = g.address - ctx->image_base, .flags = 0};
        if (g.weak) {
            one.flags |= ld::ExportWeakDefinition;
            weak = true;
        }
        if (g.object != MACHO_NONE) {
            const MachoObject &o = ctx->objects[g.object];
            const MachoNlist &n = o.symbols[g.symbol];
            if ((n.type & ld::NType) == ld::NAbs) {
                one.flags |= ld::ExportAbsolute;
                one.address = g.address;
            } else if (n.section_number - 1u < o.section_count &&
                       (o.sections[n.section_number - 1u].flags & 0xff) ==
                           ld::SThreadLocalVariables) {
                one.flags |= ld::ExportThreadLocal;
            }
        }
        exports.push_back(one);
    }
    std::sort(exports.begin(), exports.end(),
              [](const MachoExport &x, const MachoExport &y) {
                  return strcmp(x.name, y.name) < 0;
              });
    ld::exports_trie_append(out, exports);
    exports.release();
    return weak;
}

static bool macho_is_weak_import(const MachoContext *ctx,
                                 const MachoGlobalSymbol &g)
{
    return !g.coalesced && !g.strong_reference &&
           !macho_library_exporting(ctx, g.name);
}

/* ---------------- the symbol table ---------------- */

static uint32_t macho_section_index_find(uint32_t osi, const uint32_t *order,
                                         uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (order[i] == osi)
            return i + 1;
    return 0;
}

/* the number (from 1) of an object's section in the output; 0: it is not there */
static uint8_t macho_symbol_section(const MachoObject *o, const MachoNlist *n,
                                    const uint32_t *order, uint32_t nord)
{
    uint32_t s = n->section_number - 1u;
    if ((n->type & ld::NType) != ld::NSect || s >= o->section_count ||
        o->output_sections[s] == MACHO_NONE)
        return 0;
    return static_cast<uint8_t>(
        macho_section_index_find(o->output_sections[s], order, nord));
}

/* a global's definition as a symbol of TYPE */
static MachoOutputSymbol
macho_definition_symbol(MachoContext *ctx, const MachoGlobalSymbol &g,
                        uint8_t type, const uint32_t *order, uint32_t nord)
{
    MachoOutputSymbol symbol{.name = g.name,
                             .address = g.address,
                             .type = type,
                             .section = 0,
                             .description = 0};
    if (g.object == MACHO_NONE) {
        uint32_t common =
            macho_output_section_get(ctx, "__DATA", "__common", ld::SZerofill);
        symbol.section =
            static_cast<uint8_t>(macho_section_index_find(common, order, nord));
        return symbol;
    }
    const MachoObject *o = &ctx->objects[g.object];
    const MachoNlist *n = &o->symbols[g.symbol];
    if ((n->type & ld::NType) == ld::NAbs)
        symbol.type = (type & ~ld::NType) | ld::NAbs;
    symbol.section = macho_symbol_section(o, n, order, nord);
    if (g.weak)
        symbol.description = ld::NWeakDef;
    return symbol;
}

/* whether a symbol of an object is one of its own that the output names */
static bool macho_is_named_local(const MachoObject *o, uint32_t i)
{
    const MachoNlist *n = &o->symbols[i];
    if ((n->type & (ld::NStab | ld::NExt)) ||
        (n->type & ld::NType) != ld::NSect)
        return false;
    const char *name = macho_object_symbol_name(o, i);
    return name[0] && name[0] != 'l' && name[0] != 'L';
}

/* the objects' locals, and the globals no other image sees */
static void macho_local_symbols_append(MachoContext *ctx, const uint32_t *order,
                                       uint32_t nord,
                                       common::vector<MachoOutputSymbol> *out)
{
    for (const MachoObject &o : common::vspan(ctx->objects, ctx->object_count))
        for (uint32_t i = 0; i < o.symbol_count; i++) {
            if (!macho_is_named_local(&o, i))
                continue;
            uint8_t section =
                macho_symbol_section(&o, &o.symbols[i], order, nord);
            if (section)
                out->push_back(
                    {.name = macho_object_symbol_name(&o, i),
                     .address = macho_local_symbol_address(ctx, &o, i),
                     .type = ld::NSect,
                     .section = section,
                     .description = 0});
        }
    for (const MachoGlobalSymbol &g : ctx->globals)
        if (!g.exported && !g.local && (g.object != MACHO_NONE || g.common))
            out->push_back(macho_definition_symbol(
                ctx, g, ld::NSect | ld::NPrivateExternal, order, nord));
}

/* the exported definitions, by name */
static void
macho_external_symbols_append(MachoContext *ctx, const uint32_t *order,
                              uint32_t nord,
                              common::vector<MachoOutputSymbol> *out)
{
    auto *sorted = static_cast<uint32_t *>(ctx->memory.allocate_zeroed(
        (ctx->globals.size() + size_t{1}) * sizeof(uint32_t)));
    uint32_t count = 0;
    for (uint32_t g = 0; g < ctx->globals.size(); g++)
        if (ctx->globals[g].exported)
            sorted[count++] = g;
    macho_global_ids_sort_by_name(ctx, sorted, count);
    constexpr uint16_t referenced_dynamically = 0x10;
    MachoOutputSymbol header{.name = macho_header_name(ctx),
                             .address = ctx->image_base,
                             .type = ld::NSect | ld::NExt,
                             .section = 1,
                             .description = referenced_dynamically};
    bool has_header = ctx->file_type != ld::MhExecute;
    for (uint32_t g : common::vspan(sorted, count)) {
        if (!has_header && strcmp(ctx->globals[g].name, header.name) > 0) {
            out->push_back(header);
            has_header = true;
        }
        ctx->globals[g].symbol_index = out->size();
        out->push_back(macho_definition_symbol(
            ctx, ctx->globals[g], ld::NSect | ld::NExt, order, nord));
    }
    if (!has_header)
        out->push_back(header);
}

/* the imports, by name */
static void macho_import_symbols_append(MachoContext *ctx,
                                        common::vector<MachoOutputSymbol> *out)
{
    auto *sorted = static_cast<uint32_t *>(ctx->memory.allocate_zeroed(
        (ctx->imports.size() + size_t{1}) * sizeof(uint32_t)));
    uint32_t count = 0;
    for (uint32_t import : ctx->imports)
        if (!ctx->globals[import].coalesced)
            sorted[count++] = import;
    macho_global_ids_sort_by_name(ctx, sorted, count);
    for (uint32_t id : common::vspan(sorted, count)) {
        MachoGlobalSymbol &g = ctx->globals[id];
        g.symbol_index = out->size();
        /* (the library itself, also when dyld looks in all of them) */
        auto ordinal =
            static_cast<uint8_t>(macho_library_exporting(ctx, g.name));
        if (!ordinal)
            ordinal = static_cast<uint8_t>(macho_import_ordinal(ctx, g));
        auto description = static_cast<uint16_t>(ordinal << 8);
        if (macho_is_weak_import(ctx, g))
            description |= ld::NWeakRef;
        out->push_back({.name = g.name,
                        .address = 0,
                        .type = ld::NUndf | ld::NExt,
                        .section = 0,
                        .description = description});
    }
}

/* ---------------- the debug map ---------------- */

/* an object's section by its name in __DWARF */
static std::string_view macho_debug_section(const MachoObject *o,
                                            const char *name)
{
    for (const MachoSectionHeader &x :
         common::vspan(o->sections, o->section_count))
        if (!strncmp(x.segment_name.data(), "__DWARF", 16) &&
            !strncmp(x.section_name.data(), name, 16))
            return ld::text_part({static_cast<const char *>(
                                      static_cast<const void *>(o->file_bytes)),
                                  o->size},
                                 x.offset, static_cast<size_t>(x.size));
    return {};
}

/* one function or variable of an object, where it went */
struct MachoMapped {
    uint32_t symbol;
    uint8_t section;
    uint64_t address;
};

/* the symbols of object OI that the output uses, by address */
static void macho_mapped_collect(MachoContext *ctx, uint32_t oi,
                                 const uint32_t *order, uint32_t nord,
                                 common::vector<MachoMapped> *mapped)
{
    const MachoObject *o = &ctx->objects[oi];
    for (uint32_t i = 0; i < o->symbol_count; i++) {
        const MachoNlist *n = &o->symbols[i];
        if (uint32_t g = o->global_ids[i]; g != MACHO_NONE) {
            /* (another object's weak definition was taken) */
            if (ctx->globals[g].object != oi || ctx->globals[g].symbol != i)
                continue;
        } else if (!macho_is_named_local(o, i)) {
            continue;
        }
        if (uint8_t section = macho_symbol_section(o, n, order, nord))
            mapped->push_back(
                {.symbol = i,
                 .section = section,
                 .address = macho_local_symbol_address(ctx, o, i)});
    }
    std::sort(mapped->begin(), mapped->end(),
              [](const MachoMapped &x, const MachoMapped &y) {
                  if (x.address != y.address)
                      return x.address < y.address;
                  return x.symbol < y.symbol;
              });
}

/* the addresses in object O where something may end: its symbols, whether the
   output names them or not, and its sections' ends; sorted */
static void macho_ends_collect(const MachoObject *o,
                               common::vector<uint64_t> *ends)
{
    for (const MachoNlist &n : common::vspan(o->symbols, o->symbol_count))
        if (!(n.type & ld::NStab) && (n.type & ld::NType) == ld::NSect)
            ends->push_back(n.value);
    for (const MachoSectionHeader &x :
         common::vspan(o->sections, o->section_count))
        ends->push_back(x.address + x.size);
    std::sort(ends->begin(), ends->end(),
              [](uint64_t x, uint64_t y) { return x < y; });
}

/* what lldb and dsymutil find the DWARF by: the linker leaves it in the objects.
   For each object its source file, its own path and date, and where its
   functions and variables went */
static void macho_debug_map_append(MachoContext *ctx, port::Dir dirfd,
                                   const uint32_t *order, uint32_t nord,
                                   common::vector<MachoOutputSymbol> *out)
{
    auto text = [&](std::string_view a, std::string_view b) -> const char * {
        char *joined = static_cast<char *>(
            ctx->memory.allocate_zeroed(a.size() + b.size() + 1));
        memcpy(joined, a.data(), a.size());
        memcpy(joined + a.size(), b.data(), b.size());
        return joined;
    };
    auto stab = [&](uint8_t type, const char *name, uint64_t address,
                    uint8_t section, uint16_t description) {
        out->push_back({.name = name,
                        .address = address,
                        .type = type,
                        .section = section,
                        .description = description});
    };
    common::vector<MachoMapped> mapped;
    common::vector<uint64_t> ends;
    for (uint32_t oi = 0; oi < ctx->object_count; oi++) {
        const MachoObject *o = &ctx->objects[oi];
        ld::CompileUnit unit;
        ld::DebugSections sections{
            .info = macho_debug_section(o, "__debug_info"),
            .abbrev = macho_debug_section(o, "__debug_abbrev"),
            .str = macho_debug_section(o, "__debug_str"),
            .line_str = macho_debug_section(o, "__debug_line_str"),
            .str_offsets = macho_debug_section(o, "__debug_str_offs")};
        if (sections.info.empty() || !ld::compile_unit_read(sections, &unit))
            continue;
        const char *path = o->path;
        std::array<char, PATH_MAX> directory{};
        if (!port::path_is_absolute(path) &&
            port::dir_absolute_path(dirfd, directory.data(), directory.size()))
            path = text(text(directory.data(), "/"), path);
        if (o->member)
            path =
                text(text(path, "("), text({o->member, o->member_length}, ")"));
        stab(ld::StabSource, text(unit.directory, "/"), 0, 0, 0);
        stab(ld::StabSource, text(unit.name, ""), 0, 0, 0);
        stab(ld::StabObject, path, static_cast<uint64_t>(o->modified), 0, 1);
        mapped.clear();
        macho_mapped_collect(ctx, oi, order, nord, &mapped);
        ends.clear();
        macho_ends_collect(o, &ends);
        for (const MachoMapped &m : mapped) {
            const MachoNlist *n = &o->symbols[m.symbol];
            const char *name = macho_object_symbol_name(o, m.symbol);
            const MachoSectionHeader &x = o->sections[n->section_number - 1u];
            if (x.flags & ld::SAttrPureInstructions) {
                const uint64_t *end = std::ranges::upper_bound(ends, n->value);
                uint64_t size = 0;
                if (end != ends.end())
                    size = *end - n->value;
                stab(ld::StabFunctionBegin, "", m.address, m.section, 0);
                stab(ld::StabFunction, name, m.address, m.section, 0);
                stab(ld::StabFunction, "", size, 0, 0);
                stab(ld::StabFunctionEnd, "", size, m.section, 0);
            } else if (n->type & ld::NExt) {
                stab(ld::StabGlobal, name, 0, 0, 0);
            } else {
                stab(ld::StabStatic, name, m.address, m.section, 0);
            }
        }
        stab(ld::StabSource, "", 0, 1, 0);
    }
    mapped.release();
    ends.release();
}

/* ---------------- driver ---------------- */

/* the names in a file of -exported_symbols_list: one a line, '#' a comment */
static void macho_name_list_read(MachoContext *ctx, const char *path,
                                 common::vector<const char *> *names)
{
    size_t size = 0;
    auto *read =
        static_cast<char *>(port::file_read(port::CURRENT_DIR, path, &size));
    if (!read) {
        macho_error_report(ctx, "cannot read %s: %s", path, strerror(errno));
        return;
    }
    char *text = static_cast<char *>(ctx->memory.allocate_zeroed(size + 1));
    memcpy(text, read, size);
    free(read);
    const uint32_t before = names->size();
    for (char *line = text; *line;) {
        char *end = line + strcspn(line, "\n");
        char *next = end;
        if (*end)
            next++;
        *end = 0;
        line += strspn(line, " \t\r");
        line[strcspn(line, " \t\r#")] = 0;
        if (*line)
            names->push_back(line);
        line = next;
    }
    /* (an empty list exports nothing: a pattern no name fits) */
    if (names->size() == before)
        names->push_back("");
}

/* the option at argv[*I] when it is about the image as another image sees it:
   its name, its versions, what it exports and what it leaves to dyld */
static bool macho_image_option(MachoContext *ctx, int argc, char **argv, int *i,
                               const char **bundle_loader)
{
    const char *a = argv[*i];
    auto is = [&](const char *name) { return !strcmp(a, name); };
    if (is("-headerpad_max_install_names")) {
        ctx->pads_install_names = true;
        return true;
    }
    if (is("-S")) {
        ctx->strip_debug = true;
        return true;
    }
    if (*i + 1 >= argc)
        return false;
    const char *value = argv[*i + 1];
    if (is("-install_name") || is("-dylib_install_name")) {
        ctx->install_name = value;
    } else if (is("-current_version") || is("-dylib_current_version")) {
        ctx->library_version = ld::macho_version_parse(value);
    } else if (is("-compatibility_version") ||
               is("-dylib_compatibility_version")) {
        ctx->compatibility_version = ld::macho_version_parse(value);
    } else if (is("-bundle_loader")) {
        *bundle_loader = value;
    } else if (is("-headerpad")) {
        ctx->header_padding =
            static_cast<uint32_t>(strtoul(value, nullptr, 16));
    } else if (is("-U")) {
        ctx->dynamic_names.push_back(value);
    } else if (is("-exported_symbol")) {
        ctx->exported_names.push_back(value);
    } else if (is("-unexported_symbol")) {
        ctx->unexported_names.push_back(value);
    } else if (is("-exported_symbols_list")) {
        macho_name_list_read(ctx, value, &ctx->exported_names);
    } else if (is("-unexported_symbols_list")) {
        macho_name_list_read(ctx, value, &ctx->unexported_names);
    } else if (is("-undefined")) {
        if (!strcmp(value, "dynamic_lookup"))
            ctx->dynamic_lookup = true;
        else if (strcmp(value, "error"))
            macho_error_report(ctx, "-undefined %s is not supported", value);
    } else {
        return false;
    }
    ++*i;
    return true;
}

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
    ctx->libraries.release();
    ctx->library_directories.release();
    ctx->framework_directories.release();
    ctx->rpaths.release();
    ctx->dynamic_names.release();
    ctx->exported_names.release();
    ctx->unexported_names.release();
    ctx->memory.release();
    free(ctx);
}

/* one link; the state is the link's own (struct macho_context), so several can run at once; only the libraries are shared (macho-library.h) */
static int macho_link_finish(MachoContext *ctx, int status)
{
    macho_context_destroy(ctx);
    return status;
}

/* ---------------- archives ---------------- */

constexpr size_t MachoArchiveMembersMax = 256;

/* the whole file at path into the context's memory; false (with the error reported) when it cannot be read */
static bool macho_file_load(MachoContext *ctx, port::Dir dirfd,
                            const char *path, uint8_t **bytes, size_t *size,
                            int64_t *modified)
{
    if (const ld::GivenInput *given = ld::input_take(ctx->host, path)) {
        *size = given->size;
        *modified = 0;
        *bytes = static_cast<uint8_t *>(ctx->memory.allocate_zeroed(*size + 8));
        memcpy(*bytes, given->bytes, *size);
        return true;
    }
    int fd = port::file_open_read_at(dirfd, path);
    port::FileStat st{};
    if (fd < 0 || port::file_stat(fd, &st)) {
        macho_error_report(ctx, "cannot open %s: %s", path, strerror(errno));
        ld::input_seen(ctx->host, path, nullptr, 0);
        if (fd >= 0)
            port::file_close(fd);
        return false;
    }
    *size = static_cast<size_t>(st.st_size);
    *modified = st.st_mtim.tv_sec;
    *bytes = static_cast<uint8_t *>(ctx->memory.allocate_zeroed(*size + 8));
    size_t got = 0;
    while (got < *size) {
        ptrdiff_t r = port::file_read_bytes(fd, *bytes + got, *size - got);
        if (r <= 0)
            break;
        got += static_cast<size_t>(r);
    }
    port::file_close(fd);
    if (got == *size)
        ld::input_seen(ctx->host, path, *bytes, *size);
    return got == *size;
}

/* an input that is a dynamic library or its stub, not an object */
static bool macho_is_library(const uint8_t *bytes, size_t size)
{
    if (size < 16)
        return false;
    if (!memcmp(bytes, "---", 3))
        return true;
    uint32_t magic = macho_u32_load(bytes), type = macho_u32_load(bytes + 12);
    /* (a universal file, its magic big-endian: we have no universal objects) */
    return magic == 0xbebafeca ||
           (magic == ld::MhMagic64 &&
            (type == ld::MhDylib || type == ld::MhDylibStub));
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
        /* (a library's definition is used before the runtime's) */
        if (referenced && !defined &&
            (m->path != ctx->runtime_archive ||
             !macho_library_exporting(ctx, name)))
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
        if (m.kind != common::ArchiveMemberKind::File || !m.data_fits)
            continue;
        MachoObject *o = &member[count];
        o->path = path;
        o->file_bytes = const_cast<uint8_t *>(m.data);
        o->size = static_cast<size_t>(m.size);
        /* (the header's date: 12 characters behind the 16 of the name) */
        o->modified = strtoll(m.header + 16, nullptr, 10);
        o->member = m.name;
        o->member_length = m.name_length;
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

/* what a command line or a request asks for beside the context's own options */
struct MachoAsked {
    const char *output = "a.out";
    const char *bundle_loader = nullptr;
    bool is_verbose = false;
    common::vector<const char *> inputs, library_names, framework_names;

    MachoAsked() = default;
    MachoAsked(const MachoAsked &) = delete;
    MachoAsked &operator=(const MachoAsked &) = delete;
    ~MachoAsked()
    {
        inputs.release();
        library_names.release();
        framework_names.release();
    }
};

/* a link with ld64's defaults; null: no memory, which is said */
static MachoContext *macho_context_new(FILE *err, const LinkHost *host)
{
    auto *ctx = static_cast<MachoContext *>(calloc(1, sizeof(MachoContext)));
    if (!ctx) {
        if (host)
            host->messages->take(host->messages->context,
                                 {.text = "out of memory"});
        else
            fputs("vld: out of memory\n", err ? err : stderr);
        return nullptr;
    }
    ctx->diagnostics.reset(err, "vld", 20);
    ctx->host = ctx->diagnostics.host = host;
    ctx->text_section = ctx->stubs_section = ctx->got_section =
        ctx->unwind_section = MACHO_NONE;
    ctx->file_type = ld::MhExecute;
    ctx->library_version = ctx->compatibility_version = 0;
    return ctx;
}

static void macho_arguments_parse(MachoContext *ctx, int argc, char **argv,
                                  MachoAsked *asked)
{
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc) {
            asked->output = argv[++i];
            continue;
        }
        if (!strncmp(a, "-l", 2)) {
            const char *name = a + 2;
            if (!*name && i + 1 < argc)
                name = argv[++i];
            asked->library_names.push_back(name);
            continue;
        }
        if (!strcmp(a, "-arch") && i + 1 < argc) {
            if (strcmp(argv[++i], "arm64"))
                macho_error_report(ctx, "-arch %s is not supported", argv[i]);
            continue;
        }
        if (!strncmp(a, "-L", 2)) {
            const char *directory = a + 2;
            if (!*directory && i + 1 < argc)
                directory = argv[++i];
            ctx->library_directories.push_back(directory);
            continue;
        }
        if (!strncmp(a, "-F", 2)) {
            const char *directory = a + 2;
            if (!*directory && i + 1 < argc)
                directory = argv[++i];
            ctx->framework_directories.push_back(directory);
            continue;
        }
        if (!strcmp(a, "-v")) {
            asked->is_verbose = true;
            continue;
        }
        if (!strcmp(a, "-framework") && i + 1 < argc) {
            asked->framework_names.push_back(argv[++i]);
            continue;
        }
        if (!strcmp(a, "-rpath") && i + 1 < argc) {
            ctx->rpaths.push_back(argv[++i]);
            continue;
        }
        if (!strcmp(a, "-r")) {
            macho_error_report(ctx, "-r is not supported for Mach-O");
            continue;
        }
        if (!strcmp(a, "-dylib")) {
            ctx->file_type = ld::MhDylib;
            continue;
        }
        if (!strcmp(a, "-bundle")) {
            ctx->file_type = ld::MhBundle;
            continue;
        }
        if (macho_image_option(ctx, argc, argv, &i, &asked->bundle_loader))
            continue;
        if (!strcmp(a, "--vroom-stubs"))
            continue;
        // TODO: #2080 -dead_strip is accepted and removes nothing
        if (!strcmp(a, "-dead_strip") || !strcmp(a, "-no_dead_strip") ||
            !strcmp(a, "-pie") || !strcmp(a, "-dynamic") ||
            !strcmp(a, "-execute") || !strcmp(a, "-demangle") ||
            !strcmp(a, "-search_paths_first") || !strcmp(a, "-no_deduplicate"))
            continue;
        if (!strcmp(a, "-platform_version") && i + 3 < argc) {
            i += 3;
            continue;
        }
        if (!strcmp(a, "-syslibroot") && i + 1 < argc) {
            ctx->sdk_root = argv[++i];
            continue;
        }
        if (a[0] == '-' && a[1]) {
            macho_error_report(ctx, "unknown argument: %s", a);
            continue;
        }
        asked->inputs.push_back(a);
    }
}

/* the options are read: the link, and the end of `ctx` */
static int macho_link_run(MachoContext *ctx, const MachoAsked &asked,
                          port::Dir dirfd);

int macho_link(int argc, char **argv, port::Dir dirfd, FILE *err)
{
    MachoContext *ctx = macho_context_new(err, nullptr);
    if (!ctx)
        return 1;
    ctx->sdk_root = macho_sdk_root_find();
    MachoAsked asked;
    macho_arguments_parse(ctx, argc, argv, &asked);
    return macho_link_run(ctx, asked, dirfd);
}

/* `text` as the linker keeps it */
static const char *macho_text_keep(MachoContext *ctx, std::string_view text)
{
    auto *copy =
        static_cast<char *>(ctx->memory.allocate_zeroed(text.size() + 1));
    if (!text.empty())
        memcpy(copy, text.data(), text.size());
    return copy;
}

static void macho_texts_keep(MachoContext *ctx,
                             common::VspanRange<const std::string_view> texts,
                             common::vector<const char *> *to)
{
    for (const std::string_view text : texts)
        to->push_back(macho_text_keep(ctx, text));
}

static void macho_options_apply(MachoContext *ctx, const MachLinkOptions &from,
                                MachoAsked *asked)
{
    if (!from.install_name.empty())
        ctx->install_name = macho_text_keep(ctx, from.install_name);
    if (!from.current_version.empty())
        ctx->library_version =
            ld::macho_version_parse(macho_text_keep(ctx, from.current_version));
    if (!from.compatibility_version.empty())
        ctx->compatibility_version = ld::macho_version_parse(
            macho_text_keep(ctx, from.compatibility_version));
    if (!from.bundle_loader.empty())
        asked->bundle_loader = macho_text_keep(ctx, from.bundle_loader);
    macho_texts_keep(ctx, from.framework_directories,
                     &ctx->framework_directories);
    macho_texts_keep(ctx, from.exported_symbols, &ctx->exported_names);
    macho_texts_keep(ctx, from.hidden_symbols, &ctx->unexported_names);
    macho_texts_keep(ctx, from.dynamic_symbols, &ctx->dynamic_names);
    for (const std::string_view list : from.exported_symbol_lists)
        macho_name_list_read(ctx, macho_text_keep(ctx, list),
                             &ctx->exported_names);
    for (const std::string_view list : from.hidden_symbol_lists)
        macho_name_list_read(ctx, macho_text_keep(ctx, list),
                             &ctx->unexported_names);
    ctx->dynamic_lookup = from.undefined_is_dynamic;
    ctx->pads_install_names = from.install_names_padded;
}

int macho_link(const LinkRequest &request, port::Dir dirfd,
               const LinkHost &host)
{
    MachoContext *ctx = macho_context_new(nullptr, &host);
    if (!ctx)
        return 1;
    MachoAsked asked;
    const LinkOptions &from = request.options;
    ctx->sdk_root = from.sysroot.empty() ? macho_sdk_root_find()
                                         : macho_text_keep(ctx, from.sysroot);
    if (!from.output.empty())
        asked.output = macho_text_keep(ctx, from.output);
    const auto *mach = std::get_if<MachLinkOptions>(&from.format);
    if (from.kind == LinkOutput::SharedLibrary)
        ctx->file_type = mach && mach->bundle ? uint32_t{ld::MhBundle}
                                              : uint32_t{ld::MhDylib};
    if (mach)
        macho_options_apply(ctx, *mach, &asked);
    ctx->strip_debug = from.stripped != Stripped::Nothing;
    for (const std::string_view directory : from.run_directories)
        ctx->rpaths.push_back(macho_text_keep(ctx, directory));
    for (const auto &list :
         {from.library_directories, request.system_library_directories})
        for (const std::string_view directory : list)
            ctx->library_directories.push_back(macho_text_keep(ctx, directory));
    /* (the states between them change nothing for ld64) */
    for (const LinkInput &input : request.inputs)
        if (input.kind == LinkInputKind::File)
            asked.inputs.push_back(macho_text_keep(ctx, input.text));
        else if (input.kind == LinkInputKind::Library)
            asked.library_names.push_back(macho_text_keep(ctx, input.text));
        else if (input.kind == LinkInputKind::Framework)
            asked.framework_names.push_back(macho_text_keep(ctx, input.text));
    return macho_link_run(ctx, asked, dirfd);
}

/* an LC_SEGMENT_64, which its sections follow */
struct SegmentCommand {
    const char *name;
    uint64_t address, size, file_offset, file_size;
    uint32_t maximum_protection, initial_protection, section_count, flags;
};

static void segment_command_append(common::Buffer *b, const SegmentCommand &s)
{
    std::array<char, 16> name{};

    memcpy(name.data(), s.name, std::min(strlen(s.name), name.size()));
    common::buffer_value_append<uint32_t>(b, ld::LcSegment64);
    common::buffer_value_append<uint32_t>(b, 72 + 80 * s.section_count);
    common::buffer_append(b, name.data(), name.size());
    common::buffer_value_append<uint64_t>(b, s.address);
    common::buffer_value_append<uint64_t>(b, s.size);
    common::buffer_value_append<uint64_t>(b, s.file_offset);
    common::buffer_value_append<uint64_t>(b, s.file_size);
    common::buffer_value_append<uint32_t>(b, s.maximum_protection);
    common::buffer_value_append<uint32_t>(b, s.initial_protection);
    common::buffer_value_append<uint32_t>(b, s.section_count);
    common::buffer_value_append<uint32_t>(b, s.flags);
}

static int macho_link_run(MachoContext *ctx, const MachoAsked &asked,
                          port::Dir dirfd)
{
    const LinkHost *host = ctx->host;
    const char *out = asked.output, *bundle_loader = asked.bundle_loader;
    uint32_t ninputs = asked.inputs.size();
    common::vector<const char *> found;
    if (!ninputs)
        macho_error_report(ctx, "no input files");
    const bool is_program = ctx->file_type == ld::MhExecute;
    ctx->image_base = 0;
    if (is_program)
        ctx->image_base = MACHO_PROGRAM_BASE;
    if (!ctx->install_name)
        ctx->install_name = out;
    if (bundle_loader && ctx->file_type != ld::MhBundle)
        macho_error_report(ctx, "-bundle_loader is for a -bundle");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return macho_link_finish(ctx, 1);
    if (!strcmp(ctx->sdk_root, "/"))
        ctx->sdk_root = "";
    ctx->sdk_version = ld::macho_sdk_version_read(ctx->sdk_root);
    if (host) {
        const size_t size = strlen(ctx->sdk_root) + sizeof "/SDKSettings.json";
        char *path = static_cast<char *>(ctx->memory.allocate_zeroed(size));
        snprintf(path, size, "%s/SDKSettings.json", ctx->sdk_root);
        ld::input_note(host, port::CURRENT_DIR, path);
    }

    /* the libraries, each with its ordinal by its place here */
    auto in_sdk = [&](const char *directory) -> const char * {
        size_t size = strlen(ctx->sdk_root) + strlen(directory) + 1;
        char *path = static_cast<char *>(ctx->memory.allocate_zeroed(size));
        snprintf(path, size, "%s%s", ctx->sdk_root, directory);
        return path;
    };
    macho_library_add(ctx, in_sdk("/usr/lib/libSystem.B.tbd"));
    if (bundle_loader) {
        const char *why = "";
        ctx->bundle_loader =
            ld::macho_library_open(ctx->sdk_root, bundle_loader, &why);
        if (!ctx->bundle_loader)
            macho_error_report(ctx, "cannot read %s: %s", bundle_loader, why);
    }
    ctx->library_directories.push_back(in_sdk("/usr/lib"));
    ctx->framework_directories.push_back(in_sdk("/System/Library/Frameworks"));
    /* (ld64's lines, which CMake reads the implicit directories from) */
    if (asked.is_verbose) {
        FILE *to = ctx->diagnostics.error_stream;
        fputs("Library search paths:\n", to);
        for (const char *directory : ctx->library_directories)
            fprintf(to, "\t%s\n", directory);
        fputs("Framework search paths:\n", to);
        for (const char *directory : ctx->framework_directories)
            fprintf(to, "\t%s\n", directory);
    }
    for (const char *name : asked.library_names)
        macho_library_find(ctx, name, &found);
    for (const char *name : asked.framework_names)
        macho_framework_find(ctx, name);
    auto **inputs = static_cast<const char **>(
        ctx->memory.allocate_zeroed((ninputs + found.size()) * sizeof(char *)));
    memcpy(inputs, asked.inputs.data(), ninputs * sizeof(char *));
    for (const char *archive : found)
        inputs[ninputs++] = archive;
    found.release();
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
        if (!macho_file_load(ctx, dirfd, input, &o->file_bytes, &o->size,
                             &o->modified)) {
            macho_error_report(ctx, "%s: cannot read", input);
            continue;
        }
        if (common::archive_format_detect(o->file_bytes, o->size) !=
            common::ArchiveFormat::None) {
            archives[narchives++] = input;
            continue;
        }
        if (macho_is_library(o->file_bytes, o->size)) {
            macho_library_add(ctx, input);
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
        int64_t modified = 0;
        if (!macho_file_load(ctx, dirfd, archive, &bytes, &size, &modified))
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
                !strncmp(x->segment_name.data(), "__LD", 16) ||
                !strncmp(x->segment_name.data(), "__DWARF", 16))
                continue;
            if (strncmp(x->segment_name.data(), "__TEXT", 16) &&
                strncmp(x->segment_name.data(), "__DATA", 16)) {
                macho_error_report(
                    ctx, "%s: section %.16s,%.16s is not supported", o->path,
                    x->segment_name.data(), x->section_name.data());
                continue;
            }
            uint32_t osi = macho_output_section_get(
                ctx, x->segment_name.data(), x->section_name.data(), x->flags);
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
    /* undefined -> imports from the libraries */
    for (uint32_t g = 0; g < ctx->globals.size(); g++) {
        MachoGlobalSymbol *x = &ctx->globals[g];
        if (x->object != MACHO_NONE || x->common)
            continue;
        /* the image's header, as ld64 defines them */
        if (!strcmp(x->name, "___dso_handle") ||
            !strcmp(x->name, macho_header_name(ctx))) {
            x->address = ctx->image_base;
            continue;
        }
        if (macho_boundary_parse(x->name).segment) {
            x->boundary = true;
            continue;
        }
        /* a weak reference to a symbol nothing defines (the _ZTH of an
           extern thread_local) binds as a weak import: null at run time */
        if (!macho_library_exporting(ctx, x->name) && !x->strong_reference) {
            macho_import_index(ctx, g);
            continue;
        }
        if (!macho_library_exporting(ctx, x->name) &&
            !macho_found_at_run_time(ctx, x->name)) {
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
    macho_exports_mark(ctx);
    uint32_t gmain = macho_global_find_or_add(ctx, "_main", false);
    if (is_program &&
        (gmain == MACHO_NONE || ctx->globals[gmain].object == MACHO_NONE))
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
    uint32_t nsegs = 0, sizeofcmds = 0;
    if (is_program) { /* __PAGEZERO */
        nsegs = 1;
        sizeofcmds = 72;
    }
    const uint32_t first_segment = nsegs;
    for (int s = 0; s < ld::MachoSegmentCount; s++)
        if (segpresent[static_cast<size_t>(s)]) {
            nsegs++;
            sizeofcmds += 72 + 80 * nsegsecs[static_cast<size_t>(s)];
        }
    auto dylinker_sz = static_cast<uint32_t>(
        common::align_up_power(12 + strlen(dylinker) + 1, 8));
    for (const MachoLibrary *library : ctx->libraries)
        sizeofcmds += macho_dylib_command_size(library->install);
    for (const char *path : ctx->rpaths)
        sizeofcmds += macho_rpath_size(path);
    /* chained fixups, exports trie, symtab, dysymtab, uuid, build version,
     * source version, code signature; the load dylibs */
    sizeofcmds += 16 + 16 + 24 + 80 + 24 + 24 + 16 + 16;
    uint32_t ncmds = nsegs + 8 + ctx->libraries.size() + ctx->rpaths.size();
    if (is_program) { /* dylinker, main */
        ncmds += 2;
        sizeofcmds += dylinker_sz + 24;
    }
    if (ctx->file_type == ld::MhDylib) {
        ncmds++;
        sizeofcmds += macho_dylib_command_size(ctx->install_name);
    }
    /* room for install_name_tool to lengthen every path */
    if (ctx->pads_install_names)
        common::keep_max(ctx->header_padding,
                         PATH_MAX *
                             (ctx->libraries.size() + ctx->rpaths.size() + 1));

    /* layout */
    uint64_t addr = ctx->image_base + 32 + sizeofcmds + ctx->header_padding;
    std::array<uint64_t, ld::MachoSegmentCount> segstart;
    std::array<uint64_t, ld::MachoSegmentCount> segend;
    std::array<uint64_t, ld::MachoSegmentCount> segfile;
    std::array<uint64_t, ld::MachoSegmentCount> segfilesz;
    uint64_t fileoff = 0;
    segstart[ld::SegText] = ctx->image_base;
    segfile[ld::SegText] = 0;
    for (int seg = 0; seg < ld::SegLinkedit; seg++) {
        if (seg > ld::SegText) {
            segstart[static_cast<size_t>(seg)] = addr =
                common::align_up_power(addr, MACHO_PAGE_SIZE);
            segfile[static_cast<size_t>(seg)] = fileoff =
                common::align_up_power(fileoff, MACHO_PAGE_SIZE);
        }
        uint64_t fend = segstart[static_cast<size_t>(seg)];
        for (auto entry : common::vspan(order, nord)) {
            MachoOutputSection *os = &ctx->output_sections[entry];
            if (os->segment_index != seg)
                continue;
            addr = common::align_up_power(addr, os->align);
            os->address = addr;
            if (os->zerofill) {
                os->file_offset = 0;
            } else {
                os->file_offset = segfile[static_cast<size_t>(seg)] +
                                  (addr - segstart[static_cast<size_t>(seg)]);
            }
            addr += os->size;
            if (!os->zerofill)
                fend = addr;
        }
        segend[static_cast<size_t>(seg)] =
            common::align_up_power(addr, MACHO_PAGE_SIZE);
        if (seg == ld::SegText) {
            segend[static_cast<size_t>(seg)] =
                common::align_up_power(addr, MACHO_PAGE_SIZE);
            segfilesz[static_cast<size_t>(seg)] =
                segend[static_cast<size_t>(seg)] -
                segstart[static_cast<size_t>(seg)];
        } else {
            if (segpresent[static_cast<size_t>(seg)] &&
                fend > segstart[static_cast<size_t>(seg)]) {
                segfilesz[static_cast<size_t>(seg)] = common::align_up_power(
                    fend - segstart[static_cast<size_t>(seg)], MACHO_PAGE_SIZE);
            } else {
                segfilesz[static_cast<size_t>(seg)] = 0;
            }
        }
        if (seg == ld::SegText)
            fileoff = segfilesz[static_cast<size_t>(seg)];
        else if (!segfilesz[static_cast<size_t>(seg)])
            segfile[static_cast<size_t>(seg)] =
                0; /* no bytes in the file: the next segment starts where this one would have */
        else
            fileoff = segfile[static_cast<size_t>(seg)] +
                      segfilesz[static_cast<size_t>(seg)];
        if (!segpresent[static_cast<size_t>(seg)]) {
            segend[static_cast<size_t>(seg)] =
                segstart[static_cast<size_t>(seg)];
            addr = segstart[static_cast<size_t>(seg)];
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
        else if (x->boundary)
            x->address = macho_boundary_address(ctx, x->name);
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
            (ctx->fixups[k].value < ctx->image_base ||
             ctx->fixups[k].value - ctx->image_base >= (1ull << 36)))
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
        std::array<uint32_t, ld::MachoSegmentCount + 1>
            segidx; /* LC_SEGMENT ordinal of each of our segments */
        uint32_t si = first_segment;
        for (int s = 0; s < ld::MachoSegmentCount; s++) {
            if (segpresent[static_cast<size_t>(s)]) {
                segidx[static_cast<size_t>(s)] = si++;
            } else {
                segidx[static_cast<size_t>(s)] = MACHO_NONE;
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
            uint64_t lo = segstart[static_cast<size_t>(s)],
                     hi = segend[static_cast<size_t>(s)];
            uint32_t first = 0;
            while (first < ctx->fixups.size() &&
                   ctx->fixups[first].address < lo)
                first++;
            if (first == ctx->fixups.size() || ctx->fixups[first].address >= hi)
                continue;
            common::buffer_align(&cf, 4);
            auto info_off = static_cast<uint32_t>(cf.n - starts_off);
            memcpy(cf.p + seginfo_at + 4 * segidx[static_cast<size_t>(s)],
                   &info_off, 4);
            auto pages = static_cast<uint16_t>((hi - lo) / MACHO_PAGE_SIZE);
            uint32_t sz = 22 + 2 * pages;
            common::buffer_value_append<uint32_t>(&cf, sz);
            common::buffer_value_append<uint16_t>(
                &cf, static_cast<uint16_t>(MACHO_PAGE_SIZE));
            common::buffer_value_append<uint16_t>(
                &cf, 6); /* DYLD_CHAINED_PTR_64_OFFSET */
            common::buffer_value_append<uint64_t>(&cf, lo - ctx->image_base);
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
            if (macho_is_weak_import(ctx, import))
                weak_import = 1u << 8;
            auto ordinal =
                static_cast<uint8_t>(macho_import_ordinal(ctx, import));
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
    uint64_t ex_off = le.n;
    bool defines_weak = macho_exports_write(ctx, &le);
    common::buffer_align(&le, 8);
    uint64_t ex_size = le.n - ex_off;

    /* symbol table: the debug map and locals, external definitions, imports */
    common::vector<MachoOutputSymbol> syms;
    if (!ctx->strip_debug)
        macho_debug_map_append(ctx, dirfd, order, nord, &syms);
    macho_local_symbols_append(ctx, order, nord, &syms);
    const uint32_t nlocal = syms.size();
    macho_external_symbols_append(ctx, order, nord, &syms);
    const uint32_t nextdef = syms.size() - nlocal;
    macho_import_symbols_append(ctx, &syms);
    const uint32_t nundef = syms.size() - nlocal - nextdef;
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
            &le, ctx->globals[ctx->stub_globals[k]].symbol_index);
    for (uint32_t k = 0; k < ctx->got_globals.size(); k++)
        common::buffer_value_append<uint32_t>(
            &le, ctx->globals[ctx->got_globals[k]].import_index != MACHO_NONE
                     ? ctx->globals[ctx->got_globals[k]].symbol_index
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
    /* MH_HAS_TLV_DESCRIPTORS: or dyld never registers the image's TLV template */
    uint32_t header_flags = ld::MhDyldLink | ld::MhTwoLevel;
    if (!ctx->dynamic_lookup && ctx->dynamic_names.empty())
        header_flags |= ld::MhNoUndefs;
    if (is_program)
        header_flags |= ld::MhPie;
    if (ctx->file_type == ld::MhDylib)
        header_flags |= ld::MhNoReexportedDylibs;
    if (defines_weak)
        header_flags |= ld::MhWeakDefines;
    if (std::ranges::any_of(ctx->imports, [&](uint32_t g) {
            return macho_import_ordinal(ctx, ctx->globals[g]) ==
                   OrdinalWeakLookup;
        }))
        header_flags |= ld::MhBindsToWeak;
    if (ctx->has_tlv)
        header_flags |= ld::MhHasTlvDescriptors;
    {
        std::array<uint32_t, 8> mh = {static_cast<uint32_t>(ld::MhMagic64),
                                      ld::CpuArm64,
                                      0,
                                      ctx->file_type,
                                      ncmds,
                                      sizeofcmds,
                                      header_flags,
                                      0};
        common::buffer_append(&lc, mh.data(), sizeof mh);
    }
    if (is_program)
        segment_command_append(&lc,
                               {.name = "__PAGEZERO", .size = ctx->image_base});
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
        segment_command_append(
            &lc, {.name = segnames[static_cast<size_t>(s)],
                  .address = segstart[static_cast<size_t>(s)],
                  .size = segend[static_cast<size_t>(s)] -
                          segstart[static_cast<size_t>(s)],
                  .file_offset = segfile[static_cast<size_t>(s)],
                  .file_size = segfilesz[static_cast<size_t>(s)],
                  .maximum_protection = prot,
                  .initial_protection = prot,
                  .section_count = nsegsecs[static_cast<size_t>(s)],
                  .flags = s == ld::SegDataConst ? 0x10u : 0u});
        for (auto entry : common::vspan(order, nord)) {
            MachoOutputSection *os = &ctx->output_sections[entry];
            if (os->segment_index != s)
                continue;
            common::buffer_append(&lc, os->name.data(), 16);
            common::buffer_append(&lc, os->segment_name.data(), 16);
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
            if (entry == ctx->got_section)
                selected_2 = ctx->stub_globals.size();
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
    segment_command_append(
        &lc, {.name = "__LINKEDIT",
              .address = segstart[ld::SegLinkedit],
              .size = common::align_up_power(le_size, MACHO_PAGE_SIZE),
              .file_offset = segfile[ld::SegLinkedit],
              .file_size = le_size,
              .maximum_protection = 1,
              .initial_protection = 1});
    if (ctx->file_type == ld::MhDylib)
        macho_dylib_command_append(&lc, ld::LcIdDylib, ctx->install_name,
                                   ctx->library_version,
                                   ctx->compatibility_version);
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
    if (is_program) {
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
    if (ctx->sdk_version) {
        selected_5 = ctx->sdk_version;
    } else {
        selected_5 = minos;
    }
    common::buffer_value_append<uint32_t>(&lc, selected_5);
    common::buffer_value_append<uint32_t>(&lc, 0);
    common::buffer_value_append<uint32_t>(&lc, ld::LcSourceVersion);
    common::buffer_value_append<uint32_t>(&lc, 16);
    common::buffer_value_append<uint64_t>(&lc, 0);
    if (is_program) {
        common::buffer_value_append<uint32_t>(&lc, ld::LcMain);
        common::buffer_value_append<uint32_t>(&lc, 24);
        common::buffer_value_append<uint64_t>(&lc, ctx->globals[gmain].address -
                                                       ctx->image_base);
        common::buffer_value_append<uint64_t>(&lc, 0);
    }
    for (const MachoLibrary *library : ctx->libraries)
        macho_dylib_command_append(&lc, ld::LcLoadDylib, library->install,
                                   library->version, 0x10000);
    for (const char *path : ctx->rpaths) {
        size_t at = lc.n;
        common::buffer_value_append<uint32_t>(&lc, ld::LcRpath);
        common::buffer_value_append<uint32_t>(&lc, macho_rpath_size(path));
        common::buffer_value_append<uint32_t>(&lc, 12);
        common::buffer_append(&lc, path, strlen(path) + 1);
        while (lc.n - at < macho_rpath_size(path))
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
        common::vbytes_store_u32(p, 0x90000010u);
        macho_page21_store(ctx, p, s_value, p_value, "<stubs>");
        common::vbytes_store_u32(
            p + 4, 0xf9400210u | static_cast<uint32_t>((s_value & 0xfff) >> 3)
                                     << 10);
        common::vbytes_store_u32(p + 8, 0xd61f0200u);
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
            (ctx->fixups[k + 1].address - ctx->image_base) / MACHO_PAGE_SIZE ==
                (f->address - ctx->image_base) / MACHO_PAGE_SIZE) {
            uint64_t d = (ctx->fixups[k + 1].address - f->address) / 4;
            next = d;
        }
        uint64_t w = 0;
        if (f->import_index != MACHO_NONE)
            w = 1ull << 63 | next << 51 | uint64_t{f->high} << 24 |
                f->import_index;
        else
            w = next << 51 | uint64_t{f->high} << 36 |
                ((f->value - ctx->image_base) & ((1ull << 36) - 1));
        common::vbytes_store_u64(
            img + ctx->output_sections[osi].file_offset +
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
        common::vbytes_store_u32_be(sg, 0xfade0cc0);
        common::vbytes_store_u32_be(sg + 4, sig_size);
        common::vbytes_store_u32_be(sg + 8, 1);
        common::vbytes_store_u32_be(sg + 12, 0); /* CSSLOT_CODEDIRECTORY */
        common::vbytes_store_u32_be(sg + 16, 20);
        uint8_t *cd = sg + 20;
        uint32_t idlen = static_cast<uint32_t>(strlen(ident)) + 1;
        common::vbytes_store_u32_be(cd, 0xfade0c02);
        common::vbytes_store_u32_be(cd + 4, cd_size);
        common::vbytes_store_u32_be(cd + 8, 0x20400);
        common::vbytes_store_u32_be(cd + 12,
                                    0x20002); /* CS_ADHOC | CS_LINKER_SIGNED */
        common::vbytes_store_u32_be(cd + 16, 88 + idlen); /* hashOffset */
        common::vbytes_store_u32_be(cd + 20, 88);         /* identOffset */
        common::vbytes_store_u32_be(cd + 24, 0);          /* nSpecialSlots */
        common::vbytes_store_u32_be(cd + 28, nslots);
        common::vbytes_store_u32_be(cd + 32, static_cast<uint32_t>(code_limit));
        cd[36] = 32;                             /* hashSize */
        cd[37] = 2;                              /* SHA-256 */
        cd[38] = 0;                              /* platform */
        cd[39] = 12;                             /* 4 KiB pages */
        common::vbytes_store_u32_be(cd + 40, 0); /* spare2 */
        common::vbytes_store_u32_be(cd + 44, 0); /* scatterOffset */
        common::vbytes_store_u32_be(cd + 48, 0); /* teamOffset */
        common::vbytes_store_u32_be(cd + 52, 0); /* spare3 */
        common::vbytes_store_u64_be(cd + 56, 0); /* codeLimit64 */
        common::vbytes_store_u64_be(cd + 64,
                                    segfile[ld::SegText]); /* execSegBase */
        common::vbytes_store_u64_be(cd + 72,
                                    segfilesz[ld::SegText]); /* execSegLimit */
        /* CS_EXECSEG_MAIN_BINARY */
        common::vbytes_store_u64_be(cd + 80, uint64_t{is_program});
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
