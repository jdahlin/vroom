/*
 * link-options.h: what a link is asked for.
 *
 * Purpose: one vocabulary for GNU ld's, ld64's, link.exe's and wasm-ld's ways of
 * saying it.  A caller inside the process fills a LinkRequest and calls link();
 * the linkers' own command lines are for vlink.
 * Boundary: no spelling of an option, and nothing of a compiler: which startup
 * files and libraries a program needs is decided before (vroom/toolchain.h).
 * The inputs are one ordered list, since a linker's result depends on their
 * order.
 * Lifetime: plain values that own nothing; what they point to outlives the call.
 */
#ifndef VCC_LD_LINK_OPTIONS_H
#define VCC_LD_LINK_OPTIONS_H

#include <optional>
#include <stdint.h>
#include <string_view>
#include <variant>

#include "common/span.h"

namespace ld
{

enum class LinkInputKind : uint8_t {
    File,    /* text: an object, archive or shared object */
    Library, /* text: NAME, looked for in the library directories */
    /* states that hold for the inputs behind them */
    GroupBegin, /* the archives up to GroupEnd are searched until none adds */
    GroupEnd,
    WholeArchiveOn,
    WholeArchiveOff,
    AsNeededOn,
    AsNeededOff,
    PreferStatic,
    PreferShared,
    DataOn, /* the files are data of any kind, to embed (-b binary) */
    DataOff
};

/* One word of a command's ordered link inputs.  A state is an input because
   its meaning is its place among them */
struct LinkInput {
    LinkInputKind kind = LinkInputKind::File;
    std::string_view text;
};

enum class LinkOutput : uint8_t {
    Executable,
    PositionIndependentExecutable,
    StaticExecutable,
    StaticPositionIndependentExecutable,
    SharedLibrary,
    Relocatable
};

/* which references of a shared library to its own symbols nothing else can
   answer */
enum class SymbolicBinding : uint8_t { None, Functions, All };
enum class SymbolHash : uint8_t { Both, Gnu, Sysv };
/* what is done with a section that the linker script does not name */
enum class OrphanSections : uint8_t { Place, Warn, Refuse };

/* What only one object format's links have.  The alternative in use is the
   link's format: the linker never guesses it from an input */
struct ElfLinkOptions {
    std::string_view soname;
    common::VspanRange<const std::string_view> version_scripts;
    /* files of names, and names, of symbols that a shared library can answer */
    common::VspanRange<const std::string_view> dynamic_lists;
    common::VspanRange<const std::string_view> dynamic_symbols;
    /* archives, by their files' names, whose symbols are not exported; "ALL".
       Each text may be a list with commas */
    common::VspanRange<const std::string_view> excluded_archives;
    /* names whose references go to __wrap_NAME, and __real_NAME's to them */
    common::VspanRange<const std::string_view> wrapped_symbols;
    std::string_view linker_script;
    OrphanSections orphan_sections = OrphanSections::Place;
    /* what starts the program; empty: the request's */
    std::string_view dynamic_linker;
    bool interpreted = true; /* false: nothing starts it */
    bool export_dynamic = false;
    SymbolicBinding symbolic = SymbolicBinding::None;
    bool undefined_refused = false; /* also in a shared library */
    /* an undefined symbol is defined as 64 zero bytes, for code that never uses
       it; the names are written to OUTPUT.vroom-stubs */
    bool stubs = false;
    /* how the file's build id is made: "fast", "sha1", "0x...", ...; empty:
       it has none */
    std::string_view build_id;
    SymbolHash hash = SymbolHash::Both;
    bool eh_frame_header = false; /* a table to find unwind entries by */
    bool run_path_is_old =
        false; /* DT_RPATH, which LD_LIBRARY_PATH yields to */
    bool relocated_read_only = true; /* tables, once the program has started */
    bool bound_at_start = false;     /* functions too, not at their first use */
    bool never_unloaded = false;     /* dlclose leaves a shared library */
    bool relocations_kept = false;   /* the inputs', for tools that rewrite */
    bool text_relocations = false;
    bool executable_stack = false;
    /* the values are in place too, for who does not relocate */
    bool dynamic_relocations_applied = true;
    bool position_independent_veneers = false;
    bool pages_unaligned = false; /* segments follow each other directly */
    uint64_t page_size = 0;       /* the largest there may be; 0: the CPU's */
    std::string_view comment;     /* .comment's; empty: vroom's */
};
struct MachLinkOptions {
    std::string_view install_name;
    bool bundle = false;
};
struct PeLinkOptions {
    std::string_view import_library;
    /* the subsystem: console, or windows; empty: as the program's entry has it
       (main or WinMain) */
    std::optional<bool> console;
};
struct WasmLinkOptions {
    bool has_entry = true;
    bool shared_memory = false; /* for threads */
    common::VspanRange<const std::string_view> exports;
};
using LinkFormat = std::variant<ElfLinkOptions, MachLinkOptions, PeLinkOptions,
                                WasmLinkOptions>;

enum class Stripped : uint8_t { Nothing, DebugInfo, AllSymbols };
enum class LocalSymbols : uint8_t { All, Named /* not .L ones */, None };

struct LinkOptions {
    std::string_view output;
    LinkOutput kind = LinkOutput::Executable;
    std::string_view entry; /* empty: the format's usual */
    common::VspanRange<const std::string_view> library_directories;
    /* where the program looks for shared libraries when it runs */
    common::VspanRange<const std::string_view> run_directories;
    /* looked for as if an input used them */
    common::VspanRange<const std::string_view> required_symbols;
    std::string_view sysroot; /* of paths in linker scripts */
    std::string_view map;     /* a list of what went where; empty: none */
    Stripped stripped = Stripped::Nothing;
    LocalSymbols local_symbols = LocalSymbols::All;
    std::optional<bool> collect_garbage; /* empty: as the format's linkers do */
    bool garbage_listed = false;
    bool relaxes = true; /* code gets shorter where addresses allow */
    bool warnings_are_errors = false;
    bool written_despite_errors = false;
    uint32_t error_limit = 20; /* 0: none */
    LinkFormat format;
};

/* One link.  `inputs` is complete: the linkers add no startup file; what they do
   add is their own (a runtime library beside the tool, macOS's libSystem) */
struct LinkRequest {
    LinkOptions options;
    common::VspanRange<const LinkInput> inputs;
    /* behind the options' library directories */
    common::VspanRange<const std::string_view> system_library_directories;
    std::string_view dynamic_linker; /* for options that name none */
    bool is_microsoft = false; /* Windows: link.exe's rules, not MinGW's */
    bool is_64 = true;         /* WebAssembly: memory64 */
    bool is_arm = false;       /* ELF: the processor, which data has none of */
    uint32_t threads = 0;      /* an ELF link's; 0: the budget */
};

} // namespace ld
#endif
