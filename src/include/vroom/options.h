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

enum class CStandard : uint8_t { C89, C99, C11, C17, C23, C2y };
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

struct COptions {
    CStandard standard = CStandard::C17;
    bool gnu_extensions = true;
    bool microsoft_extensions = false;
    bool exceptions = false; /* cleanups run when one passes through */
};

struct CxxOptions {
    CxxStandard standard = CxxStandard::Cxx20;
    bool gnu_extensions = true;
    bool microsoft_extensions = false;
    bool exceptions = true;
    bool rtti = true;
    bool char8_type = true;
    /* implementation limits ([implimits]); clang's */
    uint32_t template_depth = 1024;
    uint32_t constexpr_depth = 512;
    uint32_t constexpr_steps = 1048576;
};

struct RustOptions {
    RustEdition edition = RustEdition::Rust2021;
};

struct AssemblerOptions {
    bool preprocessed = false; /* the C preprocessor runs first (.S) */
};

/* The language of one source, with the options only that language has: a
   layer can read no other's.  Each source of a command has its own */
using LanguageOptions =
    std::variant<COptions, CxxOptions, RustOptions, AssemblerOptions>;

/* exceptions pass through the unit's frames */
bool language_has_exceptions(const LanguageOptions &language);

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

/* What a front end was told of preprocessing.  The target's and language's
   predefined macros are not here: the library derives them, since they must
   agree with the code it generates */
struct PreprocessorOptions {
    common::VspanRange<const MacroAction> actions;          /* in order */
    common::VspanRange<const IncludeDirectory> directories; /* in order */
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
