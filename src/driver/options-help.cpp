/*
 * options-help.cpp: the compiler driver's option descriptions and formatted
 * --help output.
 */
#include "driver/options-help.h"
#include <stdio.h>
#include <string.h>

namespace driver
{

namespace
{

struct GroupInfo {
    OptionGroup group;
    const char *title;
    bool hidden;
};

constexpr GroupInfo option_groups[] = {
    {OptionGroup::Modes, "Compilation modes and output", false},
    {OptionGroup::Preprocessor, "Preprocessor and include paths", false},
    {OptionGroup::Language, "Language standards and dialect", false},
    {OptionGroup::Diagnostics, "Diagnostics and warnings", false},
    {OptionGroup::Optimization, "Optimization and code generation", false},
    {OptionGroup::Target, "Target and architecture", false},
    {OptionGroup::Debug, "Debug information", false},
    {OptionGroup::Pch, "Precompiled headers", false},
    {OptionGroup::Link, "Link driver (Linux / MinGW)", false},
    {OptionGroup::Developer, "Developer and IR inspection", true},
};

constexpr OptionHelp compiler_options[] = {
    /* Compilation modes and output */
    {OptionGroup::Modes, "-E", nullptr, "Run only the preprocessor.", false},
    {OptionGroup::Modes, "-fsyntax-only", nullptr,
     "Check syntax and semantics without generating code.", false},
    {OptionGroup::Modes, "-S", nullptr, "Compile to assembly.", false},
    {OptionGroup::Modes, "-c", nullptr, "Compile and assemble to an object.",
     false},
    {OptionGroup::Modes, "-o", "PATH", "Write output to PATH.", false},
    {OptionGroup::Modes, "-x", "LANG",
     "Treat subsequent input files as language LANG.", false},
    {OptionGroup::Modes, "-v", nullptr,
     "Show version and target information (when no input is given).", false},
    {OptionGroup::Modes, "--version", nullptr,
     "Print compiler version and target information.", false},
    {OptionGroup::Modes, "--explain", "ID",
     "Show a detailed explanation of diagnostic ID.", false},
    {OptionGroup::Modes, "--fix", nullptr,
     "Apply fix-it hints directly to source files.", false},

    /* Preprocessor and include paths */
    {OptionGroup::Preprocessor, "-I", "DIR",
     "Add DIR to the include search path.", false},
    {OptionGroup::Preprocessor, "-iquote", "DIR",
     "Add DIR to the quoted (#include \"...\") search path.", false},
    {OptionGroup::Preprocessor, "-isystem", "DIR",
     "Add DIR to the system include search path.", false},
    {OptionGroup::Preprocessor, "-idirafter", "DIR",
     "Add DIR to the end of the system include search path.", false},
    {OptionGroup::Preprocessor, "--embed-dir=", "DIR",
     "Add DIR to the #embed search path.", false},
    {OptionGroup::Preprocessor, "-D", "NAME[=VAL]",
     "Define macro NAME (default 1).", false},
    {OptionGroup::Preprocessor, "-U", "NAME", "Undefine macro NAME.", false},
    {OptionGroup::Preprocessor, "-include", "FILE",
     "Include FILE before parsing the main input.", false},
    {OptionGroup::Preprocessor, "-imacros", "FILE",
     "Include macros from FILE before parsing.", false},
    {OptionGroup::Preprocessor, "-dM", nullptr,
     "Print macro definitions in -E mode.", false},
    {OptionGroup::Preprocessor, "-dD", nullptr,
     "Print macro definitions alongside preprocessed output.", false},
    {OptionGroup::Preprocessor, "-H", nullptr,
     "Show header includes and nesting depth.", false},
    {OptionGroup::Preprocessor, "-C", nullptr,
     "Preserve comments during preprocessing.", false},
    {OptionGroup::Preprocessor, "-P", nullptr,
     "Omit linemarker output in -E mode.", false},
    {OptionGroup::Preprocessor, "-M / -MM", nullptr,
     "Output make dependency rules (excluding system headers with -MM).",
     false},
    {OptionGroup::Preprocessor, "-MD / -MMD", nullptr,
     "Write make dependency file while compiling.", false},
    {OptionGroup::Preprocessor, "-MF", "PATH",
     "Write dependency output to PATH.", false},
    {OptionGroup::Preprocessor, "-MT / -MQ", "TARGET",
     "Set dependency rule target (-MQ quotes make metacharacters).", false},
    {OptionGroup::Preprocessor, "-MP", nullptr,
     "Emit phony targets for each dependency header.", false},
    {OptionGroup::Preprocessor, "-nostdinc", nullptr,
     "Do not search standard system include directories.", false},
    {OptionGroup::Preprocessor, "-nobuiltininc", nullptr,
     "Do not search compiler built-in include directories.", false},
    {OptionGroup::Preprocessor, "-undef", nullptr,
     "Do not predefine any system-specific macros.", false},
    {OptionGroup::Preprocessor, "-fmacro-prefix-map=", "OLD=NEW",
     "Remap file source paths in __FILE__ and __BASE_FILE__.", false},

    /* Language standards and dialect */
    {OptionGroup::Language, "-std=", "STD",
     "Language standard (c89..c23, gnu89..gnu23, c++98..c++26, gnu++98..26).",
     false},
    {OptionGroup::Language, "-ansi", nullptr,
     "Equivalent to -std=c89 for C.", false},
    {OptionGroup::Language, "-stdlib=", "LIB",
     "C++ standard library (libc++, libstdc++, platform).", false},
    {OptionGroup::Language, "-nostdinc++", nullptr,
     "Do not search standard C++ include directories.", false},
    {OptionGroup::Language, "-f[no-]exceptions", nullptr,
     "Enable or disable exception handling.", false},
    {OptionGroup::Language, "-f[no-]rtti", nullptr,
     "Enable or disable run-time type information.", false},
    {OptionGroup::Language, "-f[no-]trigraphs", nullptr,
     "Enable or disable trigraph sequences.", false},
    {OptionGroup::Language, "-f[no-]signed-char", nullptr,
     "Make 'char' signed or unsigned.", false},
    {OptionGroup::Language, "-fshort-wchar", nullptr,
     "Force wchar_t to be 16-bit unsigned.", false},
    {OptionGroup::Language, "-fms-extensions", nullptr,
     "Enable Microsoft language extensions.", false},
    {OptionGroup::Language, "-fstrict-flex-arrays=", "N",
     "Control flexible array member bounds (0..3).", false},
    {OptionGroup::Language, "-f[no-]gnu89-inline", nullptr,
     "Use GNU89 inline semantics.", false},
    {OptionGroup::Language, "-pthread", nullptr,
     "Support POSIX threads in generated code.", false},

    /* Diagnostics and warnings */
    {OptionGroup::Diagnostics, "-w", nullptr, "Suppress all warnings.", false},
    {OptionGroup::Diagnostics, "-W[no-]GROUP", nullptr,
     "Enable or disable warning GROUP.", false},
    {OptionGroup::Diagnostics, "-Werror[=GROUP]", nullptr,
     "Treat warnings (or GROUP) as errors.", false},
    {OptionGroup::Diagnostics, "-pedantic[-errors]", nullptr,
     "Warn (or error) on language extensions.", false},
    {OptionGroup::Diagnostics, "-f[no-]color-diagnostics", nullptr,
     "Enable or disable colored diagnostics.", false},
    {OptionGroup::Diagnostics, "-f[no-]caret-diagnostics", nullptr,
     "Show or hide source lines and carets.", false},
    {OptionGroup::Diagnostics, "-f[no-]diagnostics-show-id", nullptr,
     "Show or hide diagnostic IDs.", false},
    {OptionGroup::Diagnostics, "-fdiagnostics-format=", "FMT",
     "Diagnostic output format (text, json, sarif).", false},
    {OptionGroup::Diagnostics, "-fdiagnostics-style=", "STYLE",
     "Diagnostic presentation style (vcc, clang, narrated).", false},
    {OptionGroup::Diagnostics, "-fdiagnostics-add-output=", "SPEC",
     "Write extra diagnostics (sarif:file=PATH or html:file=PATH).", false},
    {OptionGroup::Diagnostics, "-fdiagnostics-text-art-charset=", "SET",
     "Charset for diagnostic art (ascii, unicode, emoji, none).", false},
    {OptionGroup::Diagnostics, "-ferror-limit=", "N",
     "Stop emitting errors after N errors (0 for unlimited).", false},
    {OptionGroup::Diagnostics, "-fmacro-backtrace-limit=", "N",
     "Limit macro expansion backtrace entries.", false},
    {OptionGroup::Diagnostics, "-fspell-checking-limit=", "N",
     "Limit typo-correction suggestions (-fno-spell-checking disables).", false},

    /* Optimization and code generation */
    {OptionGroup::Optimization, "-O0 / -O1 / -O2 / -O3", nullptr,
     "Set optimization level.", false},
    {OptionGroup::Optimization, "-Os / -Oz / -Og / -Ofast", nullptr,
     "Optimize for size, minimum size, debugging, or speed.", false},
    {OptionGroup::Optimization, "-f[no-]fast-math", nullptr,
     "Allow aggressive floating-point optimizations.", false},
    {OptionGroup::Optimization, "-ffp-contract=", "MODE",
     "Control fused multiply-add contraction (on, off, fast).", false},
    {OptionGroup::Optimization, "-f[no-]pie / -f[no-]pic", nullptr,
     "Generate position-independent executable or code.", false},
    {OptionGroup::Optimization, "-ffunction-sections", nullptr,
     "Place each function in its own section.", false},
    {OptionGroup::Optimization, "-fdata-sections", nullptr,
     "Place each data item in its own section.", false},
    {OptionGroup::Optimization, "-fvisibility=", "VIS",
     "Set default symbol visibility (default, hidden, protected).", false},
    {OptionGroup::Optimization, "-fvisibility-inlines-hidden", nullptr,
     "Give inline C++ member functions hidden visibility.", false},
    {OptionGroup::Optimization, "-ftls-model=", "MODEL",
     "Set thread-local storage model.", false},
    {OptionGroup::Optimization, "-ffreestanding", nullptr,
     "Compile for a freestanding environment.", false},
    {OptionGroup::Optimization, "-fno-builtin[-NAME]", nullptr,
     "Disable implicit built-in function recognition.", false},
    {OptionGroup::Optimization, "-f[no-]omit-frame-pointer", nullptr,
     "Omit or keep the frame pointer register.", false},
    {OptionGroup::Optimization, "-f[no-]optimize-sibling-calls", nullptr,
     "Enable or disable tail-call optimization.", false},
    {OptionGroup::Optimization, "-f[no-]asynchronous-unwind-tables", nullptr,
     "Generate unwind tables for all instructions.", false},
    {OptionGroup::Optimization, "-f[no-]wrapv", nullptr,
     "Treat signed integer overflow as two's complement wrap.", false},
    {OptionGroup::Optimization, "-f[no-]finite-loops", nullptr,
     "Assume loops without side effects terminate.", false},
    {OptionGroup::Optimization, "-f[no-]jump-tables", nullptr,
     "Enable or disable switch jump tables.", false},
    {OptionGroup::Optimization, "-f[no-]vectorize", nullptr,
     "Enable or disable the loop vectorizer.", false},
    {OptionGroup::Optimization, "-f[no-]rotate-loops", nullptr,
     "Enable or disable loop rotation.", false},
    {OptionGroup::Optimization, "-f[no-]shrink-wrap", nullptr,
     "Enable or disable prologue shrink-wrapping (arm64).", false},
    {OptionGroup::Optimization, "-fstack-protector[-strong|-all]", nullptr,
     "Enable stack smashing protection.", false},
    {OptionGroup::Optimization, "-fcf-protection[=MODE]", nullptr,
     "Enable control-flow protection (branch, full, return, none).", false},
    {OptionGroup::Optimization, "-ftrivial-auto-var-init=", "KIND",
     "Initialize trivial automatic variables (zero, uninitialized).", false},
    {OptionGroup::Optimization, "-finstrument-functions", nullptr,
     "Generate instrumentation calls on function entry and exit.", false},
    {OptionGroup::Optimization, "-fpatchable-function-entry=", "N[,M]",
     "Generate N NOPs at function entry (M before entry point).", false},

    /* Target and architecture */
    {OptionGroup::Target, "--target=", "TRIPLE",
     "Generate code for the given target triple.", false},
    {OptionGroup::Target, "--sysroot", "DIR",
     "Use DIR as the logical root directory for headers and libraries.", false},
    {OptionGroup::Target, "-resource-dir", "DIR",
     "Directory for compiler resource headers.", false},
    {OptionGroup::Target, "-march=", "ARCH",
     "Target architecture or feature set.", false},
    {OptionGroup::Target, "-mcpu=", "CPU", "Target specific CPU.", false},
    {OptionGroup::Target, "-mcmodel=tiny", nullptr,
     "Use the tiny code model.", false},
    {OptionGroup::Target, "-mstrict-align", nullptr,
     "Disallow unaligned memory accesses.", false},
    {OptionGroup::Target, "-mgeneral-regs-only", nullptr,
     "Generate code using only general-purpose registers.", false},
    {OptionGroup::Target, "-m[no-]red-zone", nullptr,
     "Enable or disable the x86-64 red zone.", false},
    {OptionGroup::Target, "-m[no-]sse / -m[no-]sse2 / -m[no-]mmx", nullptr,
     "Enable or disable x86 vector instruction sets.", false},
    {OptionGroup::Target, "-mmacos-version-min=", "VER",
     "Set minimum macOS deployment target version.", false},
    {OptionGroup::Target, "-m[no-]ms-bitfields", nullptr,
     "Use Microsoft struct bit-field layout.", false},
    {OptionGroup::Target, "-municode", nullptr,
     "Define UNICODE for Windows targets.", false},

    /* Debug information */
    {OptionGroup::Debug, "-g / -g0 / -g1 / -g2 / -g3", nullptr,
     "Generate (or disable with -g0) debug information.", false},
    {OptionGroup::Debug, "-gdwarf-N", nullptr,
     "Generate DWARF version N (2..5) debug information.", false},
    {OptionGroup::Debug, "-gline-tables-only", nullptr,
     "Emit debug line number tables only.", false},
    {OptionGroup::Debug, "-fdebug-compilation-dir=", "DIR",
     "Set the compilation directory recorded in debug info.", false},

    /* Precompiled headers */
    {OptionGroup::Pch, "-emit-pch", nullptr,
     "Generate a precompiled header recipe.", false},
    {OptionGroup::Pch, "-include-pch", "FILE",
     "Include a precompiled header file.", false},
    {OptionGroup::Pch, "-ignore-pch", nullptr,
     "Ignore -include-pch and parse headers directly.", false},
    {OptionGroup::Pch, "-fpch-image", nullptr,
     "Use or write a mapped memory image beside a PCH recipe (first arg).",
     false},

    /* Link driver */
    {OptionGroup::Link, "-L", "DIR", "Add DIR to library search path.", false},
    {OptionGroup::Link, "-l", "NAME", "Link with library NAME.", false},
    {OptionGroup::Link, "-Wl,", "ARG,...",
     "Pass comma-separated arguments to the linker.", false},
    {OptionGroup::Link, "-Xlinker", "ARG", "Pass ARG to the linker.", false},
    {OptionGroup::Link, "-shared / -static", nullptr,
     "Build a shared library or link statically.", false},
    {OptionGroup::Link, "-nostdlib / -nodefaultlibs / -nostartfiles", nullptr,
     "Omit standard libraries or startup files when linking.", false},

    /* Developer and IR inspection (hidden by default; shown with --help-hidden) */
    {OptionGroup::Developer, "-fcxx-dump=", "WHAT",
     "Dump C++ front-end phase output (-fcxx-dump=help lists them).", true},
    {OptionGroup::Developer, "-fcxx-prefix=", "FILE",
     "Stop C++ analysis after prefix header FILE.", true},
    {OptionGroup::Developer, "--cmp", "PATH",
     "Compare preprocessed token stream against PATH.", true},
    {OptionGroup::Developer, "--lint", nullptr,
     "Run front-end style and naming checks.", true},
    {OptionGroup::Developer, "--vcc-layout-checks", nullptr,
     "Dump struct/union layout checks.", true},
    {OptionGroup::Developer, "--vcc-tokhash", nullptr,
     "Compute and print preprocessed token hash.", true},
    {OptionGroup::Developer, "--vcc-tokcount", nullptr,
     "Count preprocessed tokens without hashing.", true},
    {OptionGroup::Developer, "--vcc-cmp-nocache", nullptr,
     "Disable reference token-hash cache in --cmp mode.", true},
    {OptionGroup::Developer, "-fvcc-time", nullptr,
     "Report job timing on stderr.", true},
    {OptionGroup::Developer, "-fvcc-threads=", "N",
     "Set codegen helper thread count.", true},
    {OptionGroup::Developer, "-f[no-]vir-verify", nullptr,
     "Verify VIR invariants after passes.", true},
    {OptionGroup::Developer, "-f[no-]vir-dump", nullptr,
     "Dump VIR before and after optimization.", true},
    {OptionGroup::Developer, "-fvir-passes=", "SPEC",
     "Select VIR optimization passes to run.", true},
    {OptionGroup::Developer, "-fvir-dump-after=", "PASS",
     "Dump VIR after PASS.", true},
    {OptionGroup::Developer, "-fvir-bisect-limit=", "N",
     "Bisect VIR transformations up to limit N.", true},
    {OptionGroup::Developer, "-fvir-probe=", "MASK",
     "Insert probe NOPs after allocator edits matching MASK.", true},
};

void print_option_line(FILE *out, const OptionHelp &opt)
{
    char left[64];
    if (opt.metavar) {
        size_t len = strlen(opt.spelling);
        char last = len > 0 ? opt.spelling[len - 1] : '\0';
        const char *sep = (last == '=' || last == ',') ? "" : " ";
        snprintf(left, sizeof(left), "  %s%s%s", opt.spelling, sep,
                 opt.metavar);
    } else {
        snprintf(left, sizeof(left), "  %s", opt.spelling);
    }
    if (strlen(left) < 34)
        fprintf(out, "%-34s %s\n", left, opt.description);
    else
        fprintf(out, "%s\n%34s %s\n", left, "", opt.description);
}

} // namespace

const OptionHelp *compiler_options_table(size_t *count)
{
    if (count)
        *count = sizeof(compiler_options) / sizeof(compiler_options[0]);
    return compiler_options;
}

void compiler_options_print(bool show_hidden, FILE *out)
{
    if (!out)
        out = stdout;
    for (const auto &grp : option_groups) {
        if (grp.hidden && !show_hidden)
            continue;
        fprintf(out, "\n%s:\n", grp.title);
        for (const auto &opt : compiler_options) {
            if (opt.group != grp.group)
                continue;
            if (opt.hidden && !show_hidden)
                continue;
            print_option_line(out, opt);
        }
    }
    if (!show_hidden)
        fputs("\nUse --help-hidden to also show developer and IR inspection "
              "options.\n",
              out);
}

} // namespace driver
