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

#include "common/path-prefix.h"
#include "common/span.h"
#include "diag/warning-choice.h"
#include "frontend/vector-conversions.h"

namespace vroom
{

/* ---- the target ---- */

enum class Architecture : uint8_t { X64, A64, Wasm32, Wasm64 };
enum class System : uint8_t { Linux, Darwin, Windows, Wasi, Emscripten, None };
/* the C++ ABI, record layout and calling convention where a system has two */
enum class Abi : uint8_t { Itanium, Microsoft };
/* the C library, where a system has several: Linux.  Programs of one do not run
   with the other's dynamic linker */
enum class CLibrary : uint8_t { Gnu, Musl };

/* The machine and system the output is for.  Not the host's: nothing here is
   found by looking at the machine vroom runs on (a front end that is given no
   target asks port/, for "native" host_processor_find, and writes the answer
   here) */
struct Target {
    Architecture architecture = Architecture::X64;
    System system = System::Linux;
    Abi abi = Abi::Itanium;
    /* its name as it was given, for __is_target_vendor and its like; empty: the
       usual one */
    std::string_view triple;
    CLibrary c_library = CLibrary::Gnu;
    std::string_view cpu;     /* its features; empty: the baseline */
    std::string_view tuning;  /* scheduling only; empty: as `cpu` */
    uint32_t vector_bits = 0; /* a loop's vectors at most; 0: as tuned */
    /* features over the CPU's, in order: "+avx2", "-lse" */
    common::VspanRange<const std::string_view> features;
    /* the oldest release of the system the program runs on, "11.0"; empty: the
       toolchain's choice */
    std::string_view system_version;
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
    /* an enumeration takes no more bytes than its values need */
    bool short_enumerations = false;
    /* no member is aligned to more bytes, where no #pragma pack says it; 0: as
       its type has it */
    uint8_t packing = 0;
    /* which last arrays of a record have no known bound: 0 any, 1 [], [0] and
       [1], 2 [] and [0], 3 [] alone */
    uint8_t flexible_array_strictness = 0;
    frontend::VectorConversions vector_conversions =
        frontend::VectorConversions::All;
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

/* where the files of imported modules are */
struct ModuleSource {
    std::string_view name; /* empty: `path` is a directory, of M.pcm for M */
    std::string_view path;

    bool operator==(const ModuleSource &) const = default;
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
    std::optional<bool> sized_deallocation; /* empty: the standard's */
    bool objective = false; /* Objective-C++: its macros, types and blocks */
    bool operator_names = true; /* `and`, `or`, `not` are operators */
    bool matrix_types = false;
    common::VspanRange<const ModuleSource> modules; /* the last of a name */
    /* a template's errors are found though nothing instantiates it */
    bool uninstantiated_templates_checked = false;
    bool address_field_padding = false; /* room between members to poison */
    bool new_checked = false;   /* any allocation function may return null */
    bool access_checked = true; /* private is an error to others */
    /* a returned variable is the result, where the standard only allows it */
    bool copies_elided = true;
    /* two threads may come to a local static variable at once */
    bool statics_thread_safe = true;
    /* destructors at exit are the library's they are in, and run when it is
       unloaded (__cxa_atexit); else they are all atexit's */
    bool exit_destructors_by_library = true;
    /* implementation limits ([implimits]); clang's */
    uint32_t template_depth = 1024;
    uint32_t constexpr_depth = 512;
    uint32_t constexpr_steps = 1048576;
};

enum class RustCrate : uint8_t { Program, Library, ProceduralMacros };
/* What of a program and its crates is made */
enum class RustPart : uint8_t {
    Program,         /* all that the program needs */
    OneCrate,        /* the crate, for programs that use it: what it uses of
                        others is only named */
    StandardLibrary, /* Rust's library, whatever the source is */
};
enum class RustDebugFormat : uint8_t { Full, Shallow, None }; /* of {:?} */
/* what a program does about SIGPIPE when it starts; Unsaid: std's choice */
enum class RustBrokenPipe : uint8_t { Unsaid, Kill, Error, Inherit };

enum class RustExternalKind : uint8_t {
    Path,
    Edition,
    Condition,
    Option,  /* an option of its own, as rustc writes it */
    Use,     /* NAME=CRATE: it knows that crate, by that name */
    Variable /* NAME=VALUE: what env!() has in it */
};
/* one thing said of another crate: where its root is, or how to compile it;
   the last three may be of `crate`, the program's own */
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

enum class RustRemapKind : uint8_t { Prefix, Scope };
/* FROM=TO, or where the names of files are written as those say */
struct RustRemap {
    RustRemapKind kind = RustRemapKind::Prefix;
    std::string_view value;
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
    common::VspanRange<const RustLint> lints;   /* in order: last wins */
    common::VspanRange<const RustRemap> remaps; /* in order */
    /* where the sources of core and std are (lib/rustlib/src/rust); empty: the
       front end's own small library is used */
    std::string_view sysroot;
    /* a file that keeps the library as it was read, made if it is not there;
       empty: none */
    std::string_view library_image;
    /* a file that keeps the library and the other crates as they were read, for
       the next compilation of this one; empty: none */
    std::string_view crates_image;
    /* the library compiled, which programs are linked with; empty: none */
    std::string_view library_object;
    /* the other crates compiled, objects or archives: those that `externals`
       has and that there is something of */
    common::VspanRange<const std::string_view> crate_objects;
    RustPart part = RustPart::Program;
};

struct AssemblerOptions {
    bool executable_stack = true;       /* unless the source says otherwise */
    bool dollar_in_identifiers = false; /* "a$b" is one name (in a .S) */
    bool warnings_refused = false;      /* the assembler's are errors */
    bool branch_targets_marked = false; /* arm64: the object is said to have
                                           BTI instructions */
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
    System,       /* warnings are off in its files */
    SystemC,      /* ... and what they declare is extern "C" in C++ */
    SystemCxx,    /* ... for C++ alone, behind the others */
    SystemPlainC, /* ... for C alone, behind the others */
    SystemLast,   /* after the toolchain's own */
    Framework,
    SystemFramework
};
struct IncludeDirectory {
    IncludeKind kind = IncludeKind::User;
    std::string_view path;
};

/* Which of the toolchain's headers a source can include */
struct HeaderUse {
    bool compiler = true; /* <stddef.h> and its like */
    bool c_library = true;
    bool cxx_library = true;
};

/* what preprocessed output says of macros */
enum class MacroListing : uint8_t {
    None,
    Beside, /* each #define and #undef, where it stood */
    Only    /* the macros defined at the end, and nothing else */
};

/* what the file of a precompiled header begins with */
inline constexpr std::string_view precompiled_header_line = "VROOMPCH 1\n";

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
    common::VspanRange<const common::PathPrefix>
        shown_prefixes; /* __FILE__'s */
    PrecompiledHeader precompiled;
    MacroListing macro_listing = MacroListing::None;
    /* a header that is not there is no error, but a dependency by the name it
       was asked for: something will make it */
    bool missing_headers_taken = false;
    /* C++: a unit that fails because it uses names of the standard library
       without their headers is compiled again with them, and told so by a
       warning (missing-include) */
    bool forgotten_headers_included = false;
    bool includes_listed = false;         /* each header read, by its depth */
    bool skipped_includes_listed = false; /* ... and each its guard skips */
    bool predefined_macros = true;
    bool threads = false;       /* the headers may be asked for _REENTRANT's */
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

/* One optimization that a level turns on and a command can turn on or off by
   itself (doc/OPTIMIZATION.md says what each does) */
enum class Optimization : uint8_t {
    Inlining,        /* calls of functions that need not be inlined */
    InlineFunctions, /* the same, where nothing was said of Inlining */
    RotateLoops,
    ReorderBlocks,
    ShrinkWrap,
    Vectorize,
    SlpVectorize,
    UnrollLoops,
    HoistLoopConstants,
    AddressClone,
    CarryFlags,
    RedundantExtensions,
    SinkIncrements,
    HoistLoopLoads,
    HoistLoopValues,
    HoistLoopAddresses,
    DeleteNullPointerChecks,
    SortedTables,
    StrictAliasing,
    SiblingCalls /* the last one */
};
inline constexpr uint32_t optimization_count =
    static_cast<uint32_t>(Optimization::SiblingCalls) + 1;

struct OptimizationSet {
    uint32_t bits = 0;

    constexpr bool has(Optimization one) const
    {
        return bits >> static_cast<uint32_t>(one) & 1;
    }
    constexpr void set(Optimization one, bool is_in)
    {
        const uint32_t bit = uint32_t{1} << static_cast<uint32_t>(one);
        bits = is_in ? bits | bit : bits & ~bit;
    }
};
static_assert(optimization_count <= 32);

/* a * b + c in one rounding: Expression within one expression, Fast also
   across statements */
enum class FloatContraction : uint8_t { Off, Expression, Fast };
/* how much a program can see of the exceptions its arithmetic raises */
enum class FloatExceptions : uint8_t { Ignored, MayTrap, Strict };

/* What of IEEE 754 generated code keeps to; as it stands here, all */
struct FloatOptions {
    FloatContraction contraction = FloatContraction::Expression;
    bool nans = true;
    bool infinities = true;
    bool signed_zeros = true;
    bool reassociates = false; /* (a + b) + c as a + (b + c) */
    bool reciprocals = false;  /* a / b as a * (1 / b) */
    bool approximate_functions = false;
    bool rounding_mode_varies = false; /* the program may change it */
};

enum class ThreadLocalModel : uint8_t {
    GlobalDynamic,
    LocalDynamic,
    InitialExec,
    LocalExec
};
/* how far apart code and data may be */
enum class CodeModel : uint8_t { Small, Tiny, Kernel, Medium, Large };

/* which functions check that nothing wrote past their arrays */
enum class StackProtector : uint8_t { None, Basic, Strong, All };
enum class StackGuardPlace : uint8_t {
    Default, /* the system's */
    Global,  /* the variable `symbol` */
    ThreadLocal,
    SystemRegister /* at an offset from it */
};
struct StackGuard {
    StackGuardPlace place = StackGuardPlace::Default;
    std::string_view register_name; /* a segment or system register */
    std::string_view symbol;        /* empty: __stack_chk_guard */
    std::optional<int32_t> offset;
};

/* Against attacks on indirect jumps, on x86-64 */
struct BranchProtection {
    bool targets_marked = false; /* endbr64 where one may land */
    bool shadow_stack = false;   /* returns can be checked by one */
    /* returns and indirect calls go through thunks the program has */
    bool return_thunks = false;
    bool call_thunks = false;
    bool thunk_calls_padded = false; /* room to patch them */
};

/* room at a function's entry to be patched at run time, in instructions */
struct PatchableEntry {
    uint32_t count = 0;
    uint32_t before = 0; /* of them, in front of the entry point */
};

struct DebugOptions {
    DebugInfo level = DebugInfo::None;
    uint8_t dwarf_version = 0;  /* 0: the usual one */
    std::string_view directory; /* recorded in place of the command's */
    std::string_view producer;  /* empty: vroom */
    common::VspanRange<const common::PathPrefix> prefixes; /* of its paths */
};

/* Another library's definition in the place of one that a shared library has and shows (LD_PRELOAD) */
enum class Interposition : uint8_t {
    Assumed, /* ... means the same: it may be inlined, and is called where the other one would be */
    Respected, /* ... may mean another thing */
    None,      /* there is none: the library calls its own directly */
};

/* How a program reaches a variable that another file defines (ELF; a shared library always asks the offset table) */
enum class ExternalData : uint8_t {
    Usual, /* directly where the program has a fixed address, else by the offset table */
    Direct, /* ... directly: one that a shared library has is copied into the program when it starts */
    Table,
};

/* The choices of code generation whose default is the same everywhere */
struct CodegenSettings {
    OptimizationLevel level = OptimizationLevel::O0;
    Visibility visibility = Visibility::Default;
    /* few enough globals for short offsets into their table (-fpic): only what
       __PIC__ says of it differs */
    bool small_offset_table = false;
    bool inline_members_hidden = false; /* C++ member functions */
    Interposition interposition = Interposition::Assumed;
    ExternalData external_data = ExternalData::Usual;
    CodeModel code_model = CodeModel::Small;
    /* the most general model a thread-local variable's access has */
    ThreadLocalModel thread_local_model = ThreadLocalModel::GlobalDynamic;
    FloatOptions floating;
    DebugOptions debug;
    StackGuard stack_guard;
    BranchProtection branches;
    PatchableEntry patchable_entry;
    /* a function whose frame has more bytes is warned of */
    std::optional<uint64_t> frame_size_limit;
    bool freestanding = false; /* no function has a meaning by its name */
    bool builtins = true;      /* ... nor has one otherwise */
    /* functions without one, by name */
    common::VspanRange<const std::string_view> builtins_disabled;
    /* a function begins at a multiple of so many bytes, a power of 2, or of the
       target's own if that is more */
    uint32_t function_alignment = 0;
    bool function_sections = false;
    bool data_sections = false;
    /* an ELF object holds the unit in place of its code, for the link to
       compile with the others'.  Other formats have no such objects */
    bool at_link_time = false;
    bool jump_tables = true;
    bool constants_merged = false; /* also objects that must differ */
    bool pointers_wrap = false;    /* address arithmetic may leave its object */
    bool functions_instrumented = false; /* __cyg_profile_func_enter */
    bool variables_zeroed = false;       /* those without an initializer */
    bool strict_alignment = false;       /* no unaligned access is made */
    bool general_registers_only = false;
    bool red_zone = true; /* where the ABI has one */
    bool array_bounds_checked = false;
    bool failed_check_traps = false; /* false: it is reported */
    /* WebAssembly: exceptions are its own, else none can be caught */
    bool wasm_exceptions = false;
};

/* Code generation with every choice made: what the library compiles by */
struct CodegenOptions {
    CodegenSettings settings;
    OptimizationSet optimizations;
    Relocation relocation = Relocation::Static;
    SignedOverflow signed_overflow = SignedOverflow::Undefined;
    FloatExceptions float_exceptions = FloatExceptions::Ignored;
    StackProtector stack_protector = StackProtector::None;
    bool math_errno = true;    /* sqrt(-1) sets errno */
    bool finite_loops = false; /* one that does nothing may be taken to end */
    bool frame_pointer = true;
    bool unwind_tables = false;
};

/* Code generation as a command asked for it.  An empty optional is "not said",
   which differs from every value: its default depends on the target, the
   language and other options, and codegen_options_resolve alone knows how */
struct CodegenRequest {
    CodegenSettings settings;
    OptimizationSet optimizations_on, optimizations_off; /* by name */
    std::optional<Relocation> relocation;
    std::optional<SignedOverflow> signed_overflow;
    std::optional<FloatExceptions> float_exceptions;
    std::optional<StackProtector> stack_protector;
    std::optional<bool> math_errno;
    std::optional<bool> finite_loops;
    std::optional<bool> frame_pointer;
    std::optional<bool> unwind_tables;
};

/* the one place where what was not said gets its value */
CodegenOptions codegen_options_resolve(const CodegenRequest &request,
                                       const Target &target,
                                       const LanguageOptions &language);

/* `name`, as Target::features has it without the sign, is a feature that one of
   `architecture` may have */
[[nodiscard]] bool processor_feature_known(Architecture architecture,
                                           std::string_view name);
/* what Target::cpu or Target::tuning names, where a front end's options for the
   two kinds are not the same */
enum class ProcessorName : uint8_t { Architecture, Processor, Tuning };
/* The part of `name` that A64 has nothing of: all of it, or an extension,
   "+nosuch".  No value: it is a name of that kind */
[[nodiscard]] std::optional<std::string_view>
a64_name_unknown(ProcessorName kind, std::string_view name);
/* objects of CodegenSettings::at_link_time can be made for `target` */
[[nodiscard]] bool link_time_possible(const Target &target);
/* clang or vroom has a group of warnings of this name */
[[nodiscard]] bool warning_group_known(std::string_view name);

/* a choice that only some processors have */
enum class ProcessorChoice : uint8_t {
    CodeModel,
    StrictAlignment,
    CallThunks,
    CpuFeatures /* the last one */
};
struct ProcessorChoices {
    uint8_t bits = 0;

    constexpr bool has(ProcessorChoice one) const
    {
        return bits >> static_cast<uint8_t>(one) & 1;
    }
    constexpr void add(ProcessorChoice one)
    {
        bits |= static_cast<uint8_t>(1U << static_cast<uint8_t>(one));
    }
};

/* What was chosen and `target` has not.  plan_make refuses it; a front end
   asks first, to say it in its own options' names */
ProcessorChoices choices_unsupported(const CodegenSettings &settings,
                                     const Target &target);

/* ---- diagnostics and outputs ---- */

using diag::WarningChoice;
using diag::WarningState;

/* A source whose comments say which diagnostics it has (clang's -verify): in
   place of its diagnostics, the result has how they differ from those */
struct ExpectedDiagnostics {
    /* "expected" of expected-error; empty: nothing is compared */
    common::VspanRange<const std::string_view> prefixes;
    /* those that no comment names are let be */
    bool errors_ignored = false;
    bool warnings_ignored = false;
    bool remarks_ignored = false;
    bool notes_ignored = false;
};

/* Which diagnostics are made.  How they look is the front end's */
struct DiagnosticOptions {
    common::VspanRange<const WarningChoice> warnings; /* in order: last wins */
    bool warnings_off = false;
    bool pedantic_errors =
        false; /* C++: what the standard has not is an error */
    /* errors before the compile stops, 0: no limit.  Not said: clang's 20,
       of which the last says that it stopped */
    std::optional<uint32_t> error_limit;
    bool spelling_corrected = true; /* "did you mean" */
    uint32_t spelling_limit = 50;   /* so many times; 0: always */
    uint32_t macro_notes = 6;       /* of one message's expansions; 0: all */
    bool unicode_drawings = false;  /* Diagnostic::drawing's characters */
    ExpectedDiagnostics expected;
};

/* The files one compile writes; an empty path is a file not asked for.  They
   appear together when the compile succeeds, and none does when it fails.
   Names are the front end's to choose (x.o or x.obj) */
struct OutputOptions {
    /* the object, assembly or preprocessed text, by the job's action; empty:
       the bytes are in the result */
    std::string_view main;
    std::string_view module_file; /* of a module unit: what imports read */
    std::string_view depfile;
    /* the depfile's rule names these; empty: `main` */
    common::VspanRange<const std::string_view> depfile_targets;
    bool depfile_system_headers = true;
    bool depfile_phony_targets = false;
};

} // namespace vroom
#endif
