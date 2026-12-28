/*
 * options.h: what a compile is asked for, in the library's own terms.
 *
 * Purpose: one vocabulary that every front end translates its command line
 * into, and the only one the library's layers read.
 * Boundary: a field says what is wanted ("signed overflow wraps"), never which
 * option or compiler it came from.  No spelling of an option is in here, and
 * nothing that has no effect on a result (thread counts are the session's).
 * Lifetime: plain values; strings and spans belong to the Invocation or Plan
 * that holds the options.
 */
#ifndef VCC_VROOM_OPTIONS_H
#define VCC_VROOM_OPTIONS_H

#include <optional>
#include <stdint.h>
#include <string_view>
#include <variant>

#include "common/span.h"

namespace vroom
{

/* ---- the target ---- */

enum class Architecture : uint8_t { X64, A64, Wasm32, Wasm64 };
enum class System : uint8_t { Linux, Darwin, Windows, Wasi, Emscripten, None };
/* the C++ ABI, record layout and calling convention where a system has two */
enum class Abi : uint8_t { Itanium, Microsoft };

/* The machine and system the output is for.  Not the host's: nothing here is
   found by looking at the machine vroom runs on (a front end that is given no
   target, or "native", asks port/ and writes the answer here) */
struct Target {
    Architecture architecture = Architecture::X64;
    System system = System::Linux;
    Abi abi = Abi::Itanium;
    std::string_view cpu;    /* its features; empty: the baseline */
    std::string_view tuning; /* scheduling only; empty: as `cpu` */
    /* features over the CPU's, in order: "+avx2", "-lse" */
    common::VspanRange<const std::string_view> features;
};

/* ---- the language ---- */

enum class CStandard : uint8_t { C89, C94, C99, C11, C17, C23, C2y };
enum class CxxStandard : uint8_t {
    Cxx98,
    Cxx11,
    Cxx14,
    Cxx17,
    Cxx20,
    Cxx23,
    Cxx26
};
enum class RustEdition : uint8_t { Rust2015, Rust2018, Rust2021, Rust2024 };

/* What C and C++ have in common.  An empty optional is "not said": its default
   follows from the target and the standard, and language_options_resolve fills
   it.  A job's have none empty */
struct CFamilyOptions {
    std::optional<bool> signed_char;
    std::optional<bool> short_wchar; /* wchar_t is unsigned short */
    std::optional<bool> trigraphs;
    std::optional<bool> microsoft_extensions;
    /* also what only old Microsoft compilers took; turns the extensions on */
    std::optional<bool> microsoft_compatibility;
    std::optional<bool> microsoft_bitfields; /* their record layout */
    std::optional<bool> declspec;            /* __declspec is a keyword */
    std::optional<bool> blocks;              /* ^{ } */
    bool dollar_in_identifiers = true;
    /* which last arrays of a record have no known bound: 0 any, 1 [], [0] and
       [1], 2 [] and [0], 3 [] alone */
    uint8_t flexible_array_strictness = 0;
};

struct COptions {
    CFamilyOptions family;
    CStandard standard = CStandard::C17;
    bool gnu_extensions = true;
    bool exceptions = false;        /* cleanups run when one passes through */
    std::optional<bool> gnu_inline; /* plain `inline` as in GNU C89 */
    /* "struct tag;" in a record has that record's members */
    std::optional<bool> anonymous_tagged_records;
};

struct CxxOptions {
    CFamilyOptions family;
    CxxStandard standard = CxxStandard::Cxx20;
    bool gnu_extensions = true;
    bool exceptions = true;
    bool handlers_ignored = false; /* try and throw are taken, no handler is */
    bool asynchronous_exceptions = false; /* a fault can be caught (/EHa) */
    bool rtti = true;
    std::optional<bool> char8_type;
    std::optional<bool> aligned_new;
    bool operator_names = true; /* `and`, `or`, `not` are operators */
    bool matrix_types = false;
    /* a template's errors are found though nothing instantiates it */
    bool uninstantiated_templates_checked = false;
    bool address_field_padding = false; /* room between members to poison */
    /* implementation limits ([implimits]); clang's */
    uint32_t template_depth = 1024;
    uint32_t constexpr_depth = 512;
    uint32_t constexpr_steps = 1048576;
};

enum class RustCrate : uint8_t { Program, Library, ProceduralMacros };
enum class RustDebugFormat : uint8_t { Full, Shallow, None }; /* of {:?} */
/* what a program does about SIGPIPE when it starts; Unsaid: std's choice */
enum class RustBrokenPipe : uint8_t { Unsaid, Kill, Error, Inherit };

enum class RustExternalKind : uint8_t { Path, Edition, Condition };
/* one thing said of another crate: where its root is, or how to compile it */
struct RustExternal {
    RustExternalKind kind = RustExternalKind::Path;
    std::string_view crate;
    std::string_view value;
};

enum class RustLintLevel : uint8_t {
    Allow,
    Warn,
    Deny,
    Forbid,
    ForceWarn,
    Highest /* no lint has a higher level than `lint` names */
};
struct RustLint {
    RustLintLevel level = RustLintLevel::Warn;
    std::string_view lint; /* a lint or a group of them */
};

struct RustOptions {
    RustEdition edition = RustEdition::Rust2024;
    RustCrate crate = RustCrate::Program;
    bool tests = false; /* a program that runs the #[test] functions */
    bool panic_aborts = false;
    bool contract_checks = false;
    /* empty: as the optimization level has it (language_options_resolve) */
    std::optional<bool> overflow_checks;
    std::optional<bool> debug_assertions;
    std::optional<bool> unsafe_checks; /* empty: as debug_assertions */
    RustDebugFormat debug_format = RustDebugFormat::Full;
    RustBrokenPipe broken_pipe = RustBrokenPipe::Unsaid;
    common::VspanRange<const std::string_view> conditions; /* #[cfg] */
    common::VspanRange<const std::string_view> attributes; /* #![...] */
    common::VspanRange<const RustExternal> externals;      /* in order */
    common::VspanRange<const RustLint> lints; /* in order: last wins */
};

struct AssemblerOptions {
    bool executable_stack = true; /* unless the source says otherwise */
};

/* The language of one source, with the options only that language has: a
   layer can read no other's.  Each source of a command has its own */
using LanguageOptions =
    std::variant<COptions, CxxOptions, RustOptions, AssemblerOptions>;

/* exceptions pass through the unit's frames */
bool language_has_exceptions(const LanguageOptions &language);

/* what was not said gets its value, in one place */
struct CodegenRequest;
LanguageOptions language_options_resolve(const LanguageOptions &language,
                                         const CodegenRequest &codegen,
                                         const Target &target);

/* ---- the preprocessor ---- */

enum class MacroActionKind : uint8_t {
    Define,       /* text: NAME, NAME=VALUE or NAME(ARGS)=VALUE */
    Undefine,     /* text: NAME */
    Include,      /* text: a file, read before the source */
    IncludeMacros /* ... of which only the macros are kept */
};
struct MacroAction {
    MacroActionKind kind = MacroActionKind::Define;
    std::string_view text;
};

enum class IncludeKind : uint8_t {
    Quote, /* only for #include "..." */
    User,
    System,     /* warnings are off in its files */
    SystemLast, /* after the toolchain's own */
    Framework
};
struct IncludeDirectory {
    IncludeKind kind = IncludeKind::User;
    std::string_view path;
};

/* what preprocessed output says of macros */
enum class MacroListing : uint8_t {
    None,
    Beside, /* each #define and #undef, where it stood */
    Only    /* the macros defined at the end, and nothing else */
};

/* a path that __FILE__ shows: one that begins with `from` begins with `to` */
struct PathPrefix {
    std::string_view from, to;
};

/* A precompiled header that stands for the start of the source */
struct PrecompiledHeader {
    std::string_view path; /* empty: none */
    bool replaced = false; /* the headers it was made of are read instead */
    bool validated = true; /* it is refused when one of them has changed */
    bool contents_compared = false; /* ... which their bytes tell, not times */
};

/* What a front end was told of preprocessing.  The target's and language's
   predefined macros are not here: the library derives them, since they must
   agree with the code it generates */
struct PreprocessorOptions {
    common::VspanRange<const MacroAction> actions;          /* in order */
    common::VspanRange<const IncludeDirectory> directories; /* in order */
    common::VspanRange<const std::string_view> embed_directories;
    common::VspanRange<const PathPrefix> shown_prefixes; /* the last wins */
    PrecompiledHeader precompiled;
    MacroListing macro_listing = MacroListing::None;
    bool includes_listed = false; /* each header read, by its depth */
    bool predefined_macros = true;
    bool keep_comments = false; /* in preprocessed output */
    bool line_markers = true;   /* in preprocessed output */
};

/* ---- code generation ---- */

enum class OptimizationLevel : uint8_t { O0, O1, O2, O3, Size, MinimumSize };
enum class Relocation : uint8_t {
    Static,
    PositionIndependentExecutable,
    PositionIndependent
};
enum class SignedOverflow : uint8_t { Undefined, Wraps };
enum class Visibility : uint8_t { Default, Hidden, Protected };
enum class DebugInfo : uint8_t { None, LineTables, Full };

/* Code generation with every choice made: what the library compiles by */
struct CodegenOptions {
    OptimizationLevel level = OptimizationLevel::O0;
    Relocation relocation = Relocation::Static;
    SignedOverflow signed_overflow = SignedOverflow::Undefined;
    Visibility visibility = Visibility::Default;
    DebugInfo debug = DebugInfo::None;
    bool frame_pointer = true;
    bool unwind_tables = false;
    bool freestanding = false; /* no function has a meaning by its name */
    bool function_sections = false;
    bool data_sections = false;
};

/* Code generation as a command asked for it.  An empty optional is "not said",
   which differs from every value: its default depends on the target, the
   language and other options, and codegen_options_resolve alone knows how */
struct CodegenRequest {
    OptimizationLevel level = OptimizationLevel::O0;
    std::optional<Relocation> relocation;
    std::optional<SignedOverflow> signed_overflow;
    Visibility visibility = Visibility::Default;
    DebugInfo debug = DebugInfo::None;
    std::optional<bool> frame_pointer;
    std::optional<bool> unwind_tables;
    bool freestanding = false;
    bool function_sections = false;
    bool data_sections = false;
};

/* the one place where what was not said gets its value */
CodegenOptions codegen_options_resolve(const CodegenRequest &request,
                                       const Target &target,
                                       const LanguageOptions &language);

/* ---- diagnostics and outputs ---- */

enum class WarningState : uint8_t { Off, On, Error, NotError };

/* One step of the choice of warnings.  An empty group is every warning.  Error
   turns a group on as well; NotError leaves it as on or off as it was */
struct WarningChoice {
    std::string_view group; /* the library's name: "unused-variable", "all" */
    WarningState state = WarningState::On;
};

/* Which diagnostics are made.  How they look is the front end's */
struct DiagnosticOptions {
    common::VspanRange<const WarningChoice> warnings; /* in order: last wins */
    bool warnings_off = false;
    uint32_t error_limit = 20; /* 0: none */
};

/* The files one compile writes; an empty path is a file not asked for.  They
   appear together when the compile succeeds, and none does when it fails.
   Names are the front end's to choose (x.o or x.obj) */
struct OutputOptions {
    /* the object, assembly or preprocessed text, by the job's action; empty:
       the bytes are in the result */
    std::string_view main;
    std::string_view depfile;
    /* the depfile's rule names these; empty: `main` */
    common::VspanRange<const std::string_view> depfile_targets;
    bool depfile_system_headers = true;
    bool depfile_phony_targets = false;
};

} // namespace vroom
#endif
