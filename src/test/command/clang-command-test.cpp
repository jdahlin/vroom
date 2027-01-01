/*
 * clang-command-test.cpp: clang's command line (src/command/clang.cpp): what
 * each kind of option does to the invocation, what depends on several words,
 * and what is refused, in clang's words; and GNU ld's, alone and behind -Wl,.
 * Expectations are clang 23's.
 * Exit status 0: all hold.  The test clang-command.
 */
#include <array>
#include <initializer_list>
#include <stdio.h>
#include <string_view>

#include "command/clang.h"
#include "command/gnu-linker.h"
#include "command/response-file.h"
#include "common/vector.h"
#include "port/a64native.h"

namespace
{

int failures = 0;

void check(bool holds, const char *what)
{
    if (holds)
        return;
    fprintf(stderr, "clang-command-test: failed: %s\n", what);
    failures++;
}

using Words = std::initializer_list<std::string_view>;
constexpr command::EnvironmentVariable no_environment = {};

command::ParsedCommand
parse(Words words, std::string_view program = "clang",
      const command::EnvironmentVariable &variable = no_environment)
{
    common::Owned<common::vector<std::string_view>> line;
    line.push_back(program);
    for (const std::string_view word : words)
        line.push_back(word);
    return command::clang::parse({.words = line,
                                  .environment = {&variable, &variable + 1},
                                  .directory = "/work",
                                  .default_target = "x86_64-linux-gnu",
                                  .resource_directory = "/vroom",
                                  .now = 7});
}

/* the one message is an error that says `message` */
void refuses(Words words, std::string_view message)
{
    const command::ParsedCommand parsed = parse(words);
    const auto &all = parsed.diagnostics.all();
    if (parsed.status == vroom::Status::Failed && !parsed.invocation() &&
        all.size() == 1 && all[0].message == message)
        return;
    fprintf(stderr, "clang-command-test: failed: not refused with: %.*s\n",
            static_cast<int>(message.size()), message.data());
    for (const vroom::Diagnostic &one : all)
        fprintf(stderr, "  said: %.*s\n", static_cast<int>(one.message.size()),
                one.message.data());
    failures++;
}

bool asks(const command::ParsedCommand &parsed, command::Question question)
{
    return parsed.status == vroom::Status::Ok && parsed.query() &&
           parsed.query()->question == question;
}

const vroom::SourceInput *source(const command::ParsedCommand &parsed,
                                 uint32_t index)
{
    static const vroom::SourceInput none;
    if (parsed.invocation() && index < parsed.invocation()->inputs.size())
        if (const auto *found = std::get_if<vroom::SourceInput>(
                &parsed.invocation()->inputs[index]))
            return found;
    check(false, "a source is where it should be");
    return &none;
}

void codegen()
{
    const command::ParsedCommand parsed =
        parse({"-c", "-O2", "-O3", "-fwrapv", "-fno-pic", "-fvisibility=hidden",
               "-fomit-frame-pointer", "-fno-unwind-tables", "-g", "a.c"});
    check(parsed.invocation() != nullptr, "options of code generation");
    if (!parsed.invocation())
        return;
    const vroom::CodegenRequest &request = parsed.invocation()->codegen;
    check(request.settings.level == vroom::OptimizationLevel::O3, "the last -O holds");
    check(request.signed_overflow == vroom::SignedOverflow::Wraps, "-fwrapv");
    check(request.relocation == vroom::Relocation::Static, "-fno-pic");
    check(request.settings.visibility == vroom::Visibility::Hidden, "-fvisibility=");
    check(request.frame_pointer == false, "-fomit-frame-pointer");
    check(request.unwind_tables == false, "-fno-unwind-tables");
    check(request.settings.debug.level == vroom::DebugInfo::Full, "-g");

    const command::ParsedCommand silent = parse({"-c", "a.c"});
    check(silent.invocation() && !silent.invocation()->codegen.relocation &&
              !silent.invocation()->codegen.signed_overflow,
          "what is not said stays unsaid");
}

/* clang 23's -###, for x86-64 Linux: the options it hands its compiler */
struct MathCase {
    const char *what;
    Words words;
    vroom::FloatOptions floating;
    bool math_errno;
    vroom::FloatExceptions exceptions;
};

bool same(const vroom::FloatOptions &a, const vroom::FloatOptions &b)
{
    return a.contraction == b.contraction && a.nans == b.nans &&
           a.infinities == b.infinities && a.signed_zeros == b.signed_zeros &&
           a.reassociates == b.reassociates && a.reciprocals == b.reciprocals &&
           a.approximate_functions == b.approximate_functions &&
           a.rounding_mode_varies == b.rounding_mode_varies;
}

void math()
{
    using vroom::FloatExceptions;
    constexpr vroom::FloatOptions precise;
    constexpr vroom::FloatOptions fast = {
        .contraction = vroom::FloatContraction::Fast,
        .nans = false,
        .infinities = false,
        .signed_zeros = false,
        .reassociates = true,
        .reciprocals = true,
        .approximate_functions = true};
    vroom::FloatOptions finite;
    finite.nans = finite.infinities = false;
    vroom::FloatOptions unsafe = fast;
    unsafe.nans = unsafe.infinities = true;
    vroom::FloatOptions strict;
    strict.contraction = vroom::FloatContraction::Off;
    strict.rounding_mode_varies = true;
    vroom::FloatOptions signed_fast = fast;
    signed_fast.signed_zeros = true;
    signed_fast.reassociates = false;
    vroom::FloatOptions trapping_fast = fast;
    trapping_fast.reassociates = false;
    vroom::FloatOptions ordered;
    ordered.signed_zeros = false;
    ordered.reassociates = true;

    const FloatExceptions ignored = FloatExceptions::Ignored;
    const FloatExceptions seen = FloatExceptions::Strict;
    const MathCase cases[] = {
        {"nothing", {}, precise, true, ignored},
        {"-ffast-math", {"-ffast-math"}, fast, false, ignored},
        {"-Ofast", {"-Ofast"}, fast, false, ignored},
        {"-ffast-math taken back",
         {"-ffast-math", "-fno-fast-math"},
         precise,
         true,
         ignored},
        {"-ffinite-math-only", {"-ffinite-math-only"}, finite, true, ignored},
        {"-funsafe-math-optimizations",
         {"-funsafe-math-optimizations"},
         unsafe,
         true,
         ignored},
        {"unsafe taken back",
         {"-ffast-math", "-fno-unsafe-math-optimizations"},
         finite,
         false,
         ignored},
        {"-ffp-model=fast", {"-ffp-model=fast"}, unsafe, false, ignored},
        {"-ffp-model=aggressive",
         {"-ffp-model=aggressive"},
         fast,
         false,
         ignored},
        {"-ffp-model=strict", {"-ffp-model=strict"}, strict, true, seen},
        {"-ffp-model=precise",
         {"-ffast-math", "-ffp-model=precise"},
         precise,
         true,
         ignored},
        {"-ftrapping-math", {"-ftrapping-math"}, precise, true, seen},
        {"fast with signed zeros",
         {"-ffast-math", "-fsigned-zeros"},
         signed_fast,
         false,
         ignored},
        {"fast with errno",
         {"-ffast-math", "-fmath-errno"},
         fast,
         true,
         ignored},
        {"fast with traps",
         {"-ffast-math", "-ftrapping-math"},
         trapping_fast,
         false,
         seen},
        {"-fassociative-math alone",
         {"-fassociative-math"},
         precise,
         true,
         ignored},
        {"-fassociative-math with what it needs",
         {"-fassociative-math", "-fno-signed-zeros", "-fno-trapping-math"},
         ordered,
         true,
         ignored},
    };
    for (const MathCase &one : cases) {
        common::Owned<common::vector<std::string_view>> line;
        for (const char *word : {"clang", "-c", "a.c"})
            line.push_back(word);
        for (const std::string_view word : one.words)
            line.push_back(word);
        const command::ParsedCommand parsed = command::clang::parse(
            {.words = line, .default_target = "x86_64-linux-gnu"});
        check(parsed.invocation() != nullptr, one.what);
        if (!parsed.invocation())
            continue;
        const vroom::CodegenOptions options = vroom::codegen_options_resolve(
            parsed.invocation()->codegen, parsed.invocation()->toolchain.target,
            vroom::COptions{});
        check(same(options.settings.floating, one.floating) &&
                  options.math_errno == one.math_errno &&
                  options.float_exceptions == one.exceptions,
              one.what);
    }
}

/* the one message is a warning, or an error, that says `message` */
void says(Words words, vroom::Severity severity, std::string_view message)
{
    const command::ParsedCommand parsed = parse(words);
    const auto &all = parsed.diagnostics.all();
    if (all.size() == 1 && all[0].severity == severity &&
        all[0].message == message)
        return;
    fprintf(stderr, "clang-command-test: failed: did not say: %.*s\n",
            static_cast<int>(message.size()), message.data());
    for (const vroom::Diagnostic &one : all)
        fprintf(stderr, "  said: %.*s\n", static_cast<int>(one.message.size()),
                one.message.data());
    failures++;
}

/* a processor that has more than its name says, and less */
vroom::HostProcessor some_host(vroom::Storage &storage)
{
    static constexpr auto features =
        std::to_array<std::string_view>({"+sha", "-avx2"});
    return {.architecture = vroom::Architecture::X64,
            .cpu = "haswell",
            .tuning = "haswell",
            .features = storage.array_copy<std::string_view>(features)};
}

command::ParsedCommand parse_on_host(Words words)
{
    common::Owned<common::vector<std::string_view>> line;
    line.push_back("clang");
    for (const std::string_view word : words)
        line.push_back(word);
    return command::clang::parse({.words = line,
                                  .directory = "/work",
                                  .default_target = "x86_64-linux-gnu",
                                  .resource_directory = "/vroom",
                                  .host_processor = some_host});
}

void native()
{
    for (const std::string_view word : {"-march=native", "-mcpu=native"}) {
        const command::ParsedCommand parsed =
            parse_on_host({"-mavx2", word, "-c", "a.c"});
        check(parsed.invocation() != nullptr, "native");
        if (!parsed.invocation())
            continue;
        const vroom::Target &target = parsed.invocation()->toolchain.target;
        check(target.cpu == "haswell" && target.tuning.empty() &&
                  target.features.size() == 3 && target.features[0] == "+sha" &&
                  target.features[1] == "-avx2" &&
                  target.features[2] == "+avx2",
              "native is the host, and the command's own features win");
    }
    const command::ParsedCommand tuned =
        parse_on_host({"-mtune=native", "-c", "a.c"});
    check(tuned.invocation() &&
              tuned.invocation()->toolchain.target.tuning == "haswell" &&
              tuned.invocation()->toolchain.target.cpu.empty() &&
              tuned.invocation()->toolchain.target.features.empty(),
          "-mtune=native tunes alone");
}

/* arm64's names: a wrong one would be code for another processor */
void arm64_names()
{
    constexpr std::string_view arm = "--target=aarch64-linux-gnu";
    refuses({arm, "-c", "a.c", "-mcpu=nosuch"},
            "unsupported argument 'nosuch' to option '-mcpu='");
    refuses({arm, "-c", "a.c", "-march=nosuch"},
            "unsupported argument 'nosuch' to option '-march='");
    refuses({arm, "-c", "a.c", "-mtune=nosuch"},
            "unsupported argument 'nosuch' to option '-mtune='");
    refuses({arm, "-c", "a.c", "-march=armv8.2-a+sve+nosuch"},
            "unsupported argument '+nosuch' to option '-march='");
    refuses({arm, "-c", "a.c", "-mcpu=neoverse-n1+nonosuch"},
            "unsupported argument '+nonosuch' to option '-mcpu='");
    /* each option has its own kind of names */
    refuses({arm, "-c", "a.c", "-march=cortex-a53"},
            "unsupported argument 'cortex-a53' to option '-march='");
    refuses({arm, "-c", "a.c", "-mcpu=armv8-a"},
            "unsupported argument 'armv8-a' to option '-mcpu='");
    refuses({arm, "-c", "a.c", "-march=armv8.1-a", "-mcpu=nosuch"},
            "unsupported argument 'nosuch' to option '-mcpu='");
    refuses({arm, "-c", "a.c", "-march="},
            "unsupported argument '' to option '-march='");
    /* the host is another machine, or none that can be asked */
    refuses({arm, "-c", "a.c", "-mcpu=native"},
            "unsupported argument 'native' to option '-mcpu='");
    for (const std::string_view word :
         {"-march=armv8.2-a+sve+dotprod+crypto", "-march=ARMv8.1a+rdma",
          "-march=armv9", "-mcpu=Neoverse-N1+nolse", "-mtune=cortex-a72"})
        check(parse({arm, "-c", "a.c", word}).invocation() != nullptr,
              "arm64's names are known");
    const command::ParsedCommand both = parse(
        {arm, "-c", "a.c", "-march=armv8-a+crc", "-mcpu=neoverse-n1"});
    check(both.invocation() &&
              both.invocation()->toolchain.target.cpu == "armv8-a+crc",
          "-march= says what the processor has beside -mcpu= too");
}

/* what Linux says of an arm64 processor, as its name */
void arm64_host()
{
    vroom::Storage storage;
    /* a Neoverse N1's: Armv8.2 with half precision and dot products */
    constexpr uint64_t neoverse_n1 = 0x119fff;
    const uint32_t features = port::a64_features_of_linux(neoverse_n1, 0);
    const vroom::HostProcessor host =
        vroom::a64_processor_of(features, storage);
    check(host.architecture == vroom::Architecture::A64 &&
              host.tuning == "generic" &&
              host.cpu == "armv8.2-a+aes+dotprod+fp16+rcpc+sha2",
          "a processor by Linux's bits");
    /* a Cortex-A53's */
    check(vroom::a64_processor_of(port::a64_features_of_linux(0xff, 0), storage)
                  .cpu == "armv8-a+aes+crc+sha2",
          "a processor of the first ones");
}

void machine()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.c", "-mno-red-zone", "-mcmodel=kernel", "-mavx2",
               "-mno-sse4", "-mfunction-return=thunk-extern",
               "-mstack-protector-guard=tls", "-mstack-protector-guard-reg=gs",
               "-mstack-protector-guard-offset=-8", "-march=x86-64-v3",
               "-fcf-protection=branch", "-fpatchable-function-entry=5,2"});
    check(parsed.invocation() != nullptr, "options of the machine");
    if (!parsed.invocation())
        return;
    const vroom::CodegenSettings &settings =
        parsed.invocation()->codegen.settings;
    const vroom::Target &target = parsed.invocation()->toolchain.target;
    check(!settings.red_zone &&
              settings.code_model == vroom::CodeModel::Kernel &&
              settings.branches.return_thunks &&
              settings.branches.targets_marked &&
              !settings.branches.shadow_stack,
          "-m options");
    check(settings.stack_guard.place == vroom::StackGuardPlace::ThreadLocal &&
              settings.stack_guard.register_name == "gs" &&
              settings.stack_guard.offset == -8,
          "the stack protector's guard");
    check(target.cpu == "x86-64-v3" && target.features.size() == 2 &&
              target.features[0] == "+avx2" && target.features[1] == "-sse4.1",
          "-march and the features");
    check(settings.patchable_entry.count == 5 &&
              settings.patchable_entry.before == 2,
          "-fpatchable-function-entry");
    refuses({"-c", "a.c", "-mfoo"}, "unknown argument: '-mfoo'");
    refuses({"-c", "a.c", "-mstrict-align"},
            "unsupported option '-mstrict-align' for target "
            "'x86_64-linux-gnu'");
    refuses({"-c", "a.c", "--target=aarch64-linux-gnu", "-msse2"},
            "unsupported option '-msse2' for target 'aarch64-linux-gnu'");
    refuses({"-c", "a.c", "--target=aarch64-linux-gnu", "-maes"},
            "unsupported option '-maes' for target 'aarch64-linux-gnu'");
    refuses({"-c", "a.c", "--target=aarch64-linux-gnu", "-Xclang",
             "-target-feature", "-Xclang", "+nosuch"},
            "unsupported option '-target-feature +nosuch' for target "
            "'aarch64-linux-gnu'");
    refuses({"-c", "a.c", "-Xclang", "-target-feature", "-Xclang", "+mte"},
            "unsupported option '-target-feature +mte' for target "
            "'x86_64-linux-gnu'");
    refuses({"-c", "a.c", "-mcmodel=tiny"},
            "unsupported argument 'tiny' to option '-mcmodel=' for target "
            "'x86_64-linux-gnu'");
    refuses({"-c", "a.c", "-fpatchable-function-entry=1,3"},
            "the second argument of '-fpatchable-function-entry' must be "
            "smaller than the first argument");
    refuses({"-c", "a.c", "-gdwarf-9"}, "unknown argument: '-gdwarf-9'");
    refuses({"-c", "a.c", "-flax-vector-conversions=x"},
            "invalid value 'x' in '-flax-vector-conversions=x'");
    refuses({"-c", "a.c", "-ftrivial-auto-var-init=x"},
            "invalid value 'x' in '-ftrivial-auto-var-init=x'");
}

void optimizations()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.c", "-fno-tree-vectorize", "-funroll-loops",
               "-fno-unroll-loops", "-frotate-loops", "-fno-builtin-memcpy",
               "-fno-builtin", "-gdwarf-4", "-fstack-protector-strong"});
    check(parsed.invocation() != nullptr, "optimizations by name");
    if (!parsed.invocation())
        return;
    const vroom::CodegenRequest &request = parsed.invocation()->codegen;
    using vroom::Optimization;
    check(request.optimizations_off.has(Optimization::Vectorize) &&
              request.optimizations_off.has(Optimization::UnrollLoops) &&
              !request.optimizations_on.has(Optimization::UnrollLoops) &&
              request.optimizations_on.has(Optimization::RotateLoops),
          "the last word on one holds");
    check(!request.settings.builtins &&
              request.settings.builtins_disabled.size() == 1 &&
              request.settings.builtins_disabled[0] == "memcpy",
          "-fno-builtin and -fno-builtin-NAME");
    check(request.settings.debug.level == vroom::DebugInfo::Full &&
              request.settings.debug.dwarf_version == 4,
          "-gdwarf-4");
    check(request.stack_protector == vroom::StackProtector::Strong,
          "-fstack-protector-strong");
}

void expected_diagnostics()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.cc", "-Xclang", "-verify=one,two,one", "-Xclang",
               "-verify-ignore-unexpected=note,warning"});
    const vroom::ExpectedDiagnostics &expected =
        parsed.invocation()->diagnostics.expected;
    check(expected.prefixes.size() == 2 && expected.prefixes[1] == "two" &&
              expected.notes_ignored && expected.warnings_ignored &&
              !expected.errors_ignored && !expected.remarks_ignored,
          "-verify's prefixes, each once, and what is let be");
    const command::ParsedCommand alone = parse({"-c", "a.cc", "-verify"});
    check(alone.invocation()->diagnostics.expected.prefixes.size() == 1 &&
              alone.invocation()->diagnostics.expected.prefixes[0] ==
                  "expected",
          "-verify's own prefix");
    refuses({"-c", "a.cc", "-verify=1a"},
            "invalid value '1a' in '-verify=': a prefix begins with a letter "
            "and has letters, digits, '-' and '_'");
    refuses({"-c", "a.cc", "-verify-ignore-unexpected=x"},
            "invalid value 'x' in '-verify-ignore-unexpected=x'");
    refuses({"-c", "a.rs", "--extern-edition", "keeper=2016"},
            "invalid value 'keeper=2016' in '--extern-edition'");
    refuses({"-c", "a.c", "--test"}, "unknown argument: '--test'");
}

void not_implemented()
{
    /* (clang traps whichever of the two comes last) */
    says({"-c", "a.c", "-ftrapv", "-fwrapv"}, vroom::Severity::Warning,
         "-ftrapv is not implemented yet: signed overflow does not trap");
    /* (ELF objects can hold a unit; the others cannot yet) */
    constexpr const char *elf = "--target=x86_64-linux-gnu";
    constexpr const char *windows = "--target=x86_64-pc-windows-msvc";
    check(parse({elf, "-c", "a.c", "-flto"})
                  .invocation()
                  ->codegen.settings.at_link_time &&
              !parse({elf, "-c", "a.c", "-flto", "-fno-lto"})
                   .invocation()
                   ->codegen.settings.at_link_time,
          "-flto and -fno-lto");
    constexpr std::string_view lto =
        "-flto=thin is not implemented yet: nothing is optimized at link time";
    says({windows, "-c", "a.c", "-flto=thin"}, vroom::Severity::Warning, lto);
    says({windows, "-c", "a.c", "-flto=thin", "-Werror"}, vroom::Severity::Error, lto);
    says({windows, "-c", "a.c", "-flto=thin", "-Werror",
          "-Wno-error=unused-command-line-argument"},
         vroom::Severity::Warning, lto);
    for (const Words quiet :
         {Words{windows, "-c", "a.c", "-flto=thin", "-fno-lto"},
          Words{elf, "-c", "a.c", "-flto=thin", "-Werror"},
          Words{windows, "-c", "a.c", "-flto", "-w"},
          Words{windows, "-c", "a.c", "-flto", "-Qunused-arguments"},
          Words{windows, "-c", "a.c", "-flto", "-Wno-unused-command-line-argument"},
          Words{"-c", "a.cc", "-fcommon"},
          Words{"-c", "a.cc", "-finput-charset=utf-8", "-fno-strict-enums"},
          Words{"-c", "a.cc", "-finput-charset=UTF-8", "-fstrict-enums"},
          Words{"-c", "a.c", "-fexcess-precision=standard"},
          Words{"-c", "a.c", "-fintegrated-as", "-fno-crash-diagnostics",
                "-fmessage-length=0", "-no-canonical-prefixes", "-Qn"},
          Words{"-c", "a.c", "-mno-outline-atomics", "-faddrsig",
                "-fsanitize-recover=all", "-momit-leaf-frame-pointer"},
          Words{"-c", "a.c", "-gz=none", "-fno-split-stack"},
          Words{"-c", "a.cc", "-fno-ident", "-fno-unique-section-names",
                "-fdiagnostics-show-inlining-chain",
                "-fcomplete-member-pointers", "-fmodule-name=//a:b",
                "-gsimple-template-names", "-Wa,--crel,--allow-experimental-crel",
                "-Wa,-fdebug-compilation-dir,.",
                "-fsanitize-ignore-for-ubsan-feature=return"},
          Words{"--target=aarch64-linux-gnu", "-c", "a.c", "-mno-outline"},
          Words{windows, "-c", "a.c", "--start-no-unused-arguments", "-flto", "-gz",
                "-fgcse", "--param", "x=1", "--end-no-unused-arguments"},
          Words{windows, "-c", "a.c", "--start-no-unused-arguments", "-flto"},
          Words{"-c", "a.c", "-fexcess-precision=fast"},
          Words{"-c", "a.c", "-fsanitize=address,null", "-fno-sanitize=all"},
          Words{"-c", "a.cc", "-fsanitize=array-bounds", "-fsanitize-trap"}})
        check(parse(quiet).status == vroom::Status::Ok &&
                  parse(quiet).diagnostics.all().empty(),
              "no warning when it was taken back, or none is wanted");
    says({windows, "-c", "a.c", "--start-no-unused-arguments", "-gz",
          "--end-no-unused-arguments", "-flto=thin"},
         vroom::Severity::Warning, lto);
    refuses({"-c", "a.c", "-finput-charset=latin1"},
            "invalid value 'latin1' in '-finput-charset=latin1'");
    refuses({"-c", "a.c", "-fexcess-precision=none"},
            "invalid value 'none' in '-fexcess-precision=none'");
    says({"-c", "a.c", "-fno-gcse"}, vroom::Severity::Warning,
         "optimization flag '-fno-gcse' is not supported");
    says({"-c", "a.c", "-falign-jumps=8"}, vroom::Severity::Warning,
         "optimization flag '-falign-jumps=8' is not supported");
    says({"-c", "a.c", "--param", "x=1"}, vroom::Severity::Warning,
         "argument unused during compilation: '--param x=1'");
    says({"-c", "a.c", "-gz=zstd"}, vroom::Severity::Warning,
         "-gz=zstd is not implemented yet: debug information is not compressed");
    says({"-c", "a.c", "-fsplit-stack"}, vroom::Severity::Warning,
         "-fsplit-stack is not implemented yet: the stack is one piece");
    says({"-c", "a.c", "-Rpass=inline"}, vroom::Severity::Warning,
         "-Rpass=inline is not implemented yet: no optimization is reported");
    says({"-c", "a.c", "-fsave-optimization-record"}, vroom::Severity::Warning,
         "-fsave-optimization-record is not implemented yet: no record is "
         "written");
    refuses({"-c", "a.c", "-gz=x"}, "invalid value 'x' in '-gz=x'");
    refuses({"-c", "a.c", "-flto=x"}, "invalid value 'x' in '-flto=x'");
    says({"-c", "a.c", "-fsanitize=address"}, vroom::Severity::Warning,
         "-fsanitize=address is not implemented yet: nothing is checked");
    says({"-c", "a.cc", "-fsanitize=undefined", "-fsanitize-trap=undefined"},
         vroom::Severity::Warning,
         "-fsanitize=undefined is not implemented yet: only array bounds are "
         "checked");
    refuses({"-c", "a.c", "-fsanitize=foo"},
            "unsupported argument 'foo' to option '-fsanitize='");
}

void presentation()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.c", "-fdiagnostics-color", "-fno-caret-diagnostics",
               "-fdiagnostics-format=sarif", "-fdiagnostics-style=narrated",
               "-fdiagnostics-text-art-charset=emoji", "--fix",
               "-fdiagnostics-add-output=html:file=x.html",
               "-fmacro-backtrace-limit=2", "-fno-spell-checking",
               "-fvcc-threads=3"});
    const command::Presentation &look = parsed.presentation;
    check(look.color == command::ColorChoice::Always && !look.source_lines &&
              look.format == command::DiagnosticFormat::Sarif &&
              look.style == command::DiagnosticStyle::Narrated &&
              look.characters == command::DrawingCharacters::Unicode &&
              look.fixes_applied && look.html_path == "x.html" &&
              parsed.threads == 3,
          "the look of diagnostics");
    check(parsed.invocation() &&
              !parsed.invocation()->diagnostics.spelling_corrected &&
              parsed.invocation()->diagnostics.macro_notes == 2 &&
              parsed.invocation()->diagnostics.unicode_drawings,
          "how the library makes diagnostics");
    check(parse({"-c", "a.c", "-fdiagnostics-color=auto"})
                      .presentation.color == command::ColorChoice::ByTerminal &&
              parse({"-c", "a.c", "-fno-color-diagnostics"})
                      .presentation.color == command::ColorChoice::Never,
          "the other colors");
    const command::Presentation less =
        parse({"-c", "a.c", "-fno-show-column", "-fno-show-source-location",
               "-fno-diagnostics-show-line-numbers",
               "-fno-diagnostics-fixit-info", "-fdiagnostics-absolute-paths"})
            .presentation;
    check(!less.columns && !less.locations && !less.line_numbers &&
              !less.fixes_drawn && less.whole_paths && look.columns &&
              look.locations && look.line_numbers && look.fixes_drawn &&
              !look.whole_paths,
          "what is shown of a place");
    refuses({"-c", "a.c", "-fdiagnostics-color=foo"},
            "invalid value 'foo' in '-fdiagnostics-color=foo'");
}

void questions()
{
    using command::Question;
    check(asks(parse({"-print-targets"}), Question::Targets) &&
              asks(parse({"-print-runtime-dir"}), Question::RuntimeDirectory) &&
              asks(parse({"-print-effective-triple"}), Question::Target) &&
              asks(parse({"--help-hidden"}), Question::DeveloperHelp) &&
              asks(parse({"-fcxx-dump=help"}), Question::CxxInspectionHelp),
          "questions");
    const command::ParsedCommand explained = parse({"--explain", "unused"});
    check(asks(explained, Question::Explanation) &&
              explained.query()->subject == "unused",
          "--explain ID");
    check(asks(parse({"-Wl,--version"}), Question::LinkerVersion),
          "a question to the linker");
    check(parse({"-Wl,--version", "a.o"}).invocation() != nullptr,
          "... which a link does not wait for");
}

void developer()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.cc", "-fcxx-dump=syntax", "-fcxx-speculation-limit=9",
               "-fvir-verify", "-fno-vir-check", "-fvir-bisect-limit=0",
               "-fvir-probe=0x1f", "-fvir-ccmp=all", "--vcc-tokhash",
               "--vcc-tokcount"});
    check(parsed.invocation() != nullptr, "options for vroom's developers");
    if (!parsed.invocation())
        return;
    const vroom::InspectionOptions &options = parsed.invocation()->inspection;
    check(options.cxx.outputs == "syntax" &&
              options.cxx.speculation_limit == 9U && options.vir.verified &&
              options.vir.allocation_checked == false && options.vir.pass_limit == 0U &&
              options.vir.probes == 31 &&
              options.vir.compares == vroom::CompareMerging::All &&
              options.tokens.hashed && options.tokens.counted,
          "each in its component's group");
    const command::ParsedCommand plain = parse({"-c", "a.cc"});
    const command::ParsedCommand checked =
        parse({"-c", "a.cc", "-fvir-check", "-fvir-check-fails"});
    check(plain.invocation() && checked.invocation() &&
              !plain.invocation()->inspection.vir.allocation_checked &&
              checked.invocation()->inspection.vir.allocation_checked == true &&
              checked.invocation()->inspection.vir.allocation_refused,
          "-fvir-check, and the build's choice without it");
    const command::ParsedCommand lint = parse({"--lint", "a.c"});
    check(lint.invocation() && lint.invocation()->action == vroom::Action::Check,
          "--lint makes no code");
}

void linker_options()
{
    const command::ParsedCommand parsed =
        parse({"a.o", "-shared", "-Wl,-z,defs", "-z", "now",
               "-Wl,-z,max-page-size=0x4000", "-Wl,--version-script=a",
               "-Wl,--version-script=b", "-Wl,--build-id=sha1", "-u", "main",
               "-Wl,-Bsymbolic-functions", "-Wl,--no-relax", "-Wl,-Map,m",
               "-Wl,--threads=4", "-Wl,-S", "-Wl,-O1", "-Wl,--hash-style=both",
               "-Wl,--no-eh-frame-hdr", "-static-libstdc++", "-nostdlib++",
               "-fuse-ld=lld", "-Wl,--orphan-handling=warn",
               "-Wl,--emit-relocs", "-Wl,-z,nodelete", "-Wl,--exclude-libs,ALL",
               "-Wl,--exclude-libs=a.a:b.a"});
    check(parsed.invocation() != nullptr, "ld's options through clang");
    if (!parsed.invocation())
        return;
    const vroom::LinkOptions &link = parsed.invocation()->link;
    const auto *elf = std::get_if<vroom::ElfLinkOptions>(&link.format);
    check(elf && elf->undefined_refused && elf->bound_at_start &&
              elf->page_size == 0x4000 && elf->version_scripts.size() == 2 &&
              elf->build_id == "sha1" &&
              elf->symbolic == vroom::SymbolicBinding::Functions &&
              elf->hash == vroom::SymbolHash::Both && !elf->eh_frame_header &&
              elf->orphan_sections == vroom::OrphanSections::Warn &&
              elf->relocations_kept && elf->never_unloaded &&
              elf->excluded_archives.size() == 2 &&
              elf->excluded_archives[1] == "a.a:b.a",
          "what only ELF has");
    check(link.required_symbols.size() == 1 &&
              link.required_symbols[0] == "main" && !link.relaxes &&
              link.map == "m" && link.stripped == vroom::Stripped::DebugInfo &&
              parsed.threads == 4,
          "what every format has");
    check(parsed.invocation()->runtime.cxx_library_is_static &&
              !parsed.invocation()->runtime.cxx_library,
          "the C++ library");
    const command::ParsedCommand plain = parse({"a.o", "-static-pie"});
    elf = plain.invocation() ? std::get_if<vroom::ElfLinkOptions>(
                                 &plain.invocation()->link.format)
                           : nullptr;
    check(elf && elf->eh_frame_header && elf->hash == vroom::SymbolHash::Gnu &&
              plain.invocation()->link.kind ==
                  vroom::LinkOutput::StaticPositionIndependentExecutable,
          "what clang asks of a linker by itself");
    const command::ParsedCommand words = parse(
        {"a.o", "-Wl,--hash-style,sysv,--orphan-handling,error,--vroom-stubs",
         });
    elf = words.invocation() ? std::get_if<vroom::ElfLinkOptions>(
                                 &words.invocation()->link.format)
                           : nullptr;
    check(elf && elf->hash == vroom::SymbolHash::Sysv && elf->stubs &&
              elf->orphan_sections == vroom::OrphanSections::Refuse,
          "values as their own words");
    const command::ParsedCommand data =
        parse({"-r", "-Wl,-b,binary", "a.txt", "-Wl,-b,elf", "a.o",
               "-Wl,--wrap=f", "-Wl,--wrap,g"});
    elf = data.invocation() ? std::get_if<vroom::ElfLinkOptions>(
                                  &data.invocation()->link.format)
                            : nullptr;
    check(elf && elf->wrapped_symbols.size() == 2 &&
              elf->wrapped_symbols[1] == "g",
          "the names to wrap");
    check(data.invocation() && data.invocation()->inputs.size() == 4,
          "what the files are, by its place among them");
    refuses({"a.o", "-Wl,-b,text"}, "invalid value 'text' in '-b'");
    says({"a.o", "-Wl,-z,foo"}, vroom::Severity::Warning, "ignoring -z foo");
    refuses({"a.o", "-Wl,-z,max-page-size=x"},
            "invalid value 'max-page-size=x' in '-z'");
    refuses({"a.o", "-Wl,--orphan-handling=x"},
            "invalid value 'x' in '--orphan-handling=x'");
}

void output_names()
{
    /* clang 23's -### */
    const struct {
        Words words;
        std::string_view depfile, target;
    } cases[] = {{{"a.c", "-MD"}, "a.d", "a.o"},
                 {{"a.c", "-MD", "-o", "prog"}, "prog.d", "prog"},
                 {{"a.c", "-MD", "-o", "d/prog.x"}, "d/prog.d", "d/prog.x"},
                 {{"a.c", "-S", "-MD"}, "a.d", "a.o"},
                 {{"a.c", "-MMD", "-MF", "f.d", "-o", "prog"}, "f.d", "prog"}};
    for (const auto &one : cases) {
        const command::ParsedCommand parsed = parse(one.words);
        const vroom::OutputOptions &names = source(parsed, 0)->outputs;
        check(names.depfile == one.depfile &&
                  names.depfile_targets.size() == 1 &&
                  names.depfile_targets[0] == one.target,
              "a depfile's name, and what it is for");
    }
    constexpr std::string_view several =
        "cannot specify -o when generating multiple output files";
    refuses({"a.h", "b.o", "-o", "out"}, several);
    refuses({"a.h", "b.c", "-o", "out"}, several);
    check(parse({"a.c", "b.c", "c.o", "-o", "out"}).invocation() &&
              parse({"a.h", "-o", "out"}).invocation(),
          "one program, or one precompiled header, has the name");
}

void emulations()
{
    check(parse({"a.o", "-Wl,-m,elf_x86_64"}).invocation() &&
              parse({"a.o", "--target=aarch64-linux-gnu",
                     "-Wl,-m,aarch64linux"})
                  .invocation() &&
              parse({"-c", "a.c", "-Wl,-m,aarch64linux"}).invocation(),
          "-m of the target, or without a link");
    refuses({"a.o", "-Wl,-m,aarch64linux"},
            "the linker's '-m' names another processor than the target's");
}

void languages()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.c", "b.cc", "-x", "c++", "c.c", "-x", "none", "d.S",
               "-fno-exceptions", "-fno-rtti"});
    check(std::holds_alternative<vroom::COptions>(source(parsed, 0)->language),
          ".c is C");
    const auto *cxx =
        std::get_if<vroom::CxxOptions>(&source(parsed, 1)->language);
    check(cxx && !cxx->exceptions && !cxx->rtti,
          "an option behind a source is for it too");
    check(
        std::holds_alternative<vroom::CxxOptions>(source(parsed, 2)->language),
        "-x holds for what is behind it");
    check(std::holds_alternative<vroom::AssemblerOptions>(
              source(parsed, 3)->language) &&
              !source(parsed, 3)->is_preprocessed,
          "-x none: by suffix again");

    const command::ParsedCommand platform =
        parse({"a.o", "-stdlib=libc++", "-stdlib=platform"}, "/bin/clang++");
    check(platform.invocation() && !platform.invocation()->cxx_library,
          "-stdlib=platform: the system's own");
    const command::ParsedCommand own =
        parse({"a.o", "-stdlib=vroom"}, "/bin/clang++");
    check(own.invocation() &&
              own.invocation()->cxx_library == vroom::CxxLibrary::Vroom,
          "-stdlib=vroom");
    const command::ParsedCommand plus = parse({"-c", "a.c"}, "/bin/clang++");
    check(std::holds_alternative<vroom::CxxOptions>(source(plus, 0)->language),
          "clang++ takes .c as C++");
    const command::ParsedCommand standard =
        parse({"-c", "-std=gnu++17", "a.cc"});
    cxx = std::get_if<vroom::CxxOptions>(&source(standard, 0)->language);
    check(cxx && cxx->standard == vroom::CxxStandard::Cxx17 &&
              cxx->gnu_extensions,
          "-std=gnu++17");
}

const vroom::CxxOptions &cxx_of(const command::ParsedCommand &parsed)
{
    static const vroom::CxxOptions none;
    const auto *cxx =
        std::get_if<vroom::CxxOptions>(&source(parsed, 0)->language);
    check(cxx, "the source is C++");
    return cxx ? *cxx : none;
}

void language_options()
{
    const command::ParsedCommand parsed = parse(
        {"-c", "a.cc", "-funsigned-char", "-fshort-wchar", "-trigraphs",
         "-fms-compatibility", "-fno-operator-names", "-fno-aligned-new",
         "-ftemplate-depth-5", "-fbracket-depth=2048", "-fstrict-flex-arrays",
         "-fignore-exceptions"});
    const vroom::CxxOptions &cxx = cxx_of(parsed);
    check(cxx.family.signed_char == false && cxx.family.short_wchar == true &&
              cxx.family.trigraphs == true &&
              cxx.family.microsoft_compatibility == true &&
              !cxx.family.microsoft_extensions && !cxx.operator_names &&
              cxx.aligned_new == false && cxx.template_depth == 5 &&
              cxx.family.flexible_array_strictness == 3 &&
              cxx.handlers_ignored,
          "the options of C and C++");
    check(!cxx.sized_deallocation &&
              cxx_of(parse({"-c", "a.cc", "-fsized-deallocation"}))
                      .sized_deallocation == true &&
              cxx_of(parse({"-c", "a.cc", "-faligned-allocation"}))
                      .aligned_new == true,
          "the options of new and delete");
    check(cxx_of(parse({"-c", "a.mm"})).objective &&
              cxx_of(parse({"-c", "-x", "objective-c++", "a"})).objective &&
              !cxx_of(parse({"-c", "a.cc"})).objective,
          "Objective-C++ by its suffix and by -x");
    refuses({"-fstrict-flex-arrays=4", "-c", "a.c"},
            "invalid value '4' in '-fstrict-flex-arrays=4'");
    const command::ParsedCommand ansi = parse({"-c", "a.c", "-ansi"});
    const auto *c = std::get_if<vroom::COptions>(&source(ansi, 0)->language);
    check(c && c->standard == vroom::CStandard::C89 && !c->gnu_extensions,
          "-ansi");

    const vroom::Target arm = {.architecture = vroom::Architecture::A64};
    const vroom::Target windows = {.system = vroom::System::Windows,
                                   .abi = vroom::Abi::Microsoft};
    const auto on_arm = vroom::language_options_resolve(
        vroom::CxxOptions{}, vroom::CodegenRequest{}, arm);
    const auto on_windows = vroom::language_options_resolve(
        vroom::CxxOptions{}, vroom::CodegenRequest{}, windows);
    const auto *one = std::get_if<vroom::CxxOptions>(&on_arm);
    const auto *two = std::get_if<vroom::CxxOptions>(&on_windows);
    check(one && one->family.signed_char == false &&
              one->family.microsoft_extensions == false &&
              one->char8_type == true,
          "Linux on A64: char is unsigned");
    check(two && two->family.short_wchar == true &&
              two->family.microsoft_extensions == true &&
              two->family.declspec == true,
          "Windows: a short wchar_t, Microsoft's extensions");
}

void rust()
{
    const command::ParsedCommand parsed = parse(
        {"-c", "a.rs", "--edition=2018", "--crate-type", "lib",
         "-Cpanic=abort", "-Coverflow-checks", "-Zub-checks=no", "--cfg",
         "a=\"b\"", "--extern", "x=x.rs", "--extern-edition=x=2015", "--deny",
         "unused", "--cap-lints=warn"});
    const auto *rust =
        std::get_if<vroom::RustOptions>(&source(parsed, 0)->language);
    check(rust && rust->edition == vroom::RustEdition::Rust2018 &&
              rust->crate == vroom::RustCrate::Library && rust->panic_aborts &&
              rust->overflow_checks == true && rust->unsafe_checks == false &&
              !rust->debug_assertions && rust->conditions.size() == 1 &&
              rust->externals.size() == 2 && rust->externals[1].crate == "x" &&
              rust->externals[1].value == "2015" && rust->lints.size() == 2 &&
              rust->lints[1].level == vroom::RustLintLevel::Highest,
          "rustc's options");
    const command::ParsedCommand crates =
        parse({"-c", "a.rs", "--sysroot=/rust", "--extern", "x=x.rs",
               "--extern-option", "x=--crate-name=y", "--extern-use=x=",
               "--extern-env", "x=A=b=c", "--remap-path-prefix=/a=/b",
               "--remap-path-scope", "macro"});
    const auto *with =
        std::get_if<vroom::RustOptions>(&source(crates, 0)->language);
    check(with && with->sysroot == "/rust" && with->externals.size() == 4 &&
              with->externals[1].kind == vroom::RustExternalKind::Option &&
              with->externals[1].value == "--crate-name=y" &&
              with->externals[2].value.empty() &&
              with->externals[3].kind == vroom::RustExternalKind::Variable &&
              with->externals[3].value == "A=b=c" &&
              with->remaps.size() == 2 &&
              with->remaps[1].kind == vroom::RustRemapKind::Scope &&
              with->remaps[1].value == "macro",
          "what is said of each crate, and Rust's --sysroot");
    refuses({"-c", "a.rs", "--extern", "x"}, "invalid value 'x' in '--extern'");
    refuses({"-c", "a.rs", "--edition=2020"},
            "invalid value '2020' in '--edition=2020'");
}

/* options that change what is generated: clang's meaning of each */
void generated()
{
    const command::ParsedCommand parsed = parse(
        {"-c", "a.cc", "-fno-access-control", "-fno-elide-constructors",
         "-fno-threadsafe-statics", "-fno-use-cxa-atexit", "-fshort-enums",
         "-fpack-struct", "-falign-functions=33",
         "-ffile-compilation-dir=/x"});
    const auto *cxx = std::get_if<vroom::CxxOptions>(&source(parsed, 0)->language);
    check(cxx && parsed.invocation(), "C++ options");
    if (!cxx || !parsed.invocation())
        return;
    check(!cxx->access_checked && !cxx->copies_elided &&
              !cxx->statics_thread_safe && !cxx->exit_destructors_by_library,
          "those of C++ alone");
    const vroom::CFamilyOptions &family = cxx->family;
    check(family.short_enumerations && family.packing == 1,
          "-fpack-struct alone is 1");
    const vroom::CodegenSettings &settings = parsed.invocation()->codegen.settings;
    check(settings.function_alignment == 64 && settings.debug.directory == "/x",
          "an alignment is rounded up");
    const command::ParsedCommand back =
        parse({"-c", "a.c", "-fpack-struct=8", "-fno-pack-struct",
               "-falign-functions=8", "-falign-functions"});
    const auto *c = std::get_if<vroom::COptions>(&source(back, 0)->language);
    check(c && !c->family.packing &&
              back.invocation() &&
              !back.invocation()->codegen.settings.function_alignment,
          "... and taken back");
    refuses({"-c", "a.c", "-fpack-struct=3"},
            "invalid value '3' in '-fpack-struct=3'");
    refuses({"-c", "a.c", "-falign-functions=65537"},
            "invalid value '65537' in '-falign-functions=65537'");
}

void sysroot_directories()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.cc", "-Xclang", "-iwithsysroot/include/compat",
               "-iwithsysroot", "/b", "-iwithsysrootc", "-isystem", "s",
               "--sysroot=/no", "--sysroot=/sys"});
    check(parsed.invocation() != nullptr, "-iwithsysroot");
    if (!parsed.invocation())
        return;
    static constexpr std::array<std::string_view, 4> expected = {
        "s", "/sys/include/compat", "/sys/b", "c"};
    const auto &directories = parsed.invocation()->preprocessor.directories;
    check(directories.size() == expected.size(), "-iwithsysroot's directories");
    for (size_t i = 0; i < expected.size() && i < directories.size(); i++)
        check(directories[i].path == expected[i] &&
                  directories[i].kind == vroom::IncludeKind::System,
              expected[i].data());
}

/* the release in a target, as clang reads it */
void macos_versions()
{
    struct Case {
        const char *target, *option;
        std::string_view version;
        size_t messages;
    };
    static constexpr std::array cases = {
        Case{"--target=arm64-apple-macos13", "-c", "13", 0},
        Case{"--target=x86_64-apple-macosx10.15.4", "-c", "10.15.4", 0},
        Case{"--target=arm64-apple-macos", "-c", "", 0},
        Case{"--target=arm64-apple-darwin", "-c", "", 0},
        Case{"--target=arm64-apple-darwin22.4", "-c", "13.0", 0},
        Case{"--target=x86_64-apple-darwin19", "-c", "10.15", 0},
        Case{"--target=arm64-apple-darwin25", "-c", "26.0", 0},
        Case{"--target=arm64-apple-macos16", "-c", "26.0", 1},
        Case{"--target=arm64-apple-macos13", "-mmacos-version-min=13.0", "13",
             0},
        Case{"--target=arm64-apple-macos13", "-mmacos-version-min=12", "13", 1},
        Case{"--target=arm64-apple-darwin22", "-mmacos-version-min=12", "12",
             0}};
    for (const Case &one : cases) {
        const command::ParsedCommand parsed =
            parse({"-c", "a.c", one.target, one.option});
        check(parsed.invocation() &&
                  parsed.invocation()->toolchain.target.system_version ==
                      one.version &&
                  parsed.diagnostics.all().size() == one.messages,
              one.target);
    }
    refuses({"-c", "a.c", "--target=arm64-apple-macos17"},
            "invalid version number in '--target=arm64-apple-macos17'");
    refuses({"-c", "a.c", "--target=arm64-apple-darwin3"},
            "invalid Darwin version number: darwin3");
}

/* where headers are looked for, as clang orders them */
void header_directories()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.cc", "-idirafter", "l", "-iprefix", "p/",
               "-iwithprefix", "a", "-iwithprefixbefore", "b", "-I", "i",
               "-cxx-isystem", "c", "-stdlib++-isystem", "s",
               "--gcc-toolchain=/g", "-nostdlibinc"});
    check(parsed.invocation() != nullptr, "directories of headers");
    if (!parsed.invocation())
        return;
    const vroom::Invocation &all = *parsed.invocation();
    struct Expected {
        vroom::IncludeKind kind;
        std::string_view path;
    };
    constexpr std::array expected = {
        Expected{vroom::IncludeKind::SystemLast, "p/a"},
        Expected{vroom::IncludeKind::SystemLast, "l"},
        Expected{vroom::IncludeKind::User, "i"},
        Expected{vroom::IncludeKind::SystemCxx, "c"},
        Expected{vroom::IncludeKind::User, "p/b"}};
    const auto &found = all.preprocessor.directories;
    check(found.size() == expected.size(), "each of them once");
    for (size_t i = 0; i < expected.size() && i < found.size(); i++)
        check(found[i].kind == expected[i].kind &&
                  found[i].path == expected[i].path,
              "a directory where clang has it");
    check(all.cxx_library_directories.size() == 1 &&
              all.cxx_library_directories[0] == "s",
          "-stdlib++-isystem");
    check(all.toolchain.gcc_root == "/g", "--gcc-toolchain=");
    check(all.headers.compiler && !all.headers.c_library &&
              !all.headers.cxx_library,
          "-nostdlibinc");
}

void preprocessing()
{
    const command::ParsedCommand parsed =
        parse({"-E", "-dM", "-H", "a.c", "--embed-dir=d", "-Xclang",
               "-include-pch", "-Xclang", "h.pch", "-fno-validate-pch",
               "-fmacro-prefix-map=/work/=./", "-nobuiltininc",
               "-Wp,-DX=1,-UY"});
    check(parsed.invocation() != nullptr, "the preprocessor's options");
    if (!parsed.invocation())
        return;
    const vroom::PreprocessorOptions &options = parsed.invocation()->preprocessor;
    check(options.macro_listing == vroom::MacroListing::Only &&
              options.includes_listed && options.embed_directories.size() == 1,
          "-dM, -H and --embed-dir");
    check(options.precompiled.path == "h.pch" && !options.precompiled.validated,
          "-Xclang W is W");
    check(options.shown_prefixes.size() == 1 &&
              options.shown_prefixes[0].from == "/work/" &&
              options.shown_prefixes[0].to == "./",
          "-fmacro-prefix-map");
    const command::ParsedCommand both = parse(
        {"-c", "a.c", "-g", "-ffile-prefix-map=a=b",
         "-fdebug-prefix-map=c=d"});
    check(both.invocation() && both.diagnostics.all().empty() &&
              both.invocation()->preprocessor.shown_prefixes.size() == 1 &&
              both.invocation()->codegen.settings.debug.prefixes.size() == 2,
          "-ffile-prefix-map is both of the others");
    refuses({"-c", "a.c", "-ffile-prefix-map=a"},
            "invalid value 'a' in '-ffile-prefix-map=a'");
    check(!parsed.invocation()->headers.compiler, "-nobuiltininc");
    check(options.actions.size() == 2 && options.actions[0].text == "X=1",
          "-Wp,A,B is A and B");

    const command::ParsedCommand kernel =
        parse({"-c", "a.c", "-Wp,-MMD,d/.a.d", "-MQ", "a $x"});
    const vroom::OutputOptions &outputs = source(kernel, 0)->outputs;
    check(outputs.depfile == "d/.a.d" && !outputs.depfile_system_headers &&
              outputs.depfile_targets.size() == 1 &&
              outputs.depfile_targets[0] == "a\\ $$x",
          "-Wp,-MMD,FILE and -MQ");
    for (const char *option : {"-M", "-MM"}) {
        const command::ParsedCommand plain = parse({option, "m.c"});
        check(plain.invocation() &&
                  source(plain, 0)->outputs.depfile_targets.size() == 1 &&
                  source(plain, 0)->outputs.depfile_targets[0] == "m.o",
              "-M and -MM without -o name the object");
    }
    const command::ParsedCommand listing = parse({"-MM", "m.c", "-o", "x"});
    check(source(listing, 0)->outputs.depfile_targets.size() == 1 &&
              source(listing, 0)->outputs.depfile_targets[0] == "m.o",
          "... and with -o too, which names the listing");

    const command::ParsedCommand listed = parse({"-M", "-MG", "d/a.c", "-o", "x"});
    check(listed.invocation() &&
              listed.invocation()->preprocessor.missing_headers_taken &&
              source(listed, 0)->outputs.depfile_targets.size() == 1 &&
              source(listed, 0)->outputs.depfile_targets[0] == "a.o",
          "-M: for the object, whatever -o is");
    refuses({"-MG", "-MD", "-c", "a.c"},
            "option '-MG' requires '-M' or '-MM'");

    const command::ParsedCommand header = parse({"a.h", "-MD"});
    check(source(header, 0)->is_header &&
              source(header, 0)->outputs.main == "a.h.pch" &&
              source(header, 0)->outputs.depfile == "a.d",
          "a header by itself is precompiled");
    check(source(parse({"-x", "c++-header", "a.h", "-o", "y"}), 0)
                  ->outputs.main == "y",
          "... to -o's name");
    refuses({"a.h", "a.c", "-o", "x"},
            "cannot specify -o when generating multiple output files");
    refuses({"-CC", "-E", "a.c"}, "the compiler does not support '-CC'");
    refuses({"-Wa,--foo", "-c", "a.s"},
            "unsupported argument '--foo' to option '-Wa,'");
}

void outputs()
{
    check(source(parse({"-c", "d/a.c"}), 0)->outputs.main == "a.o",
          "-c: the source's name, here");
    check(source(parse({"-c", "-S", "a.c"}), 0)->outputs.main == "a.s",
          "-S stops before -c");
    check(source(parse({"-E", "a.c"}), 0)->outputs.main.empty(),
          "-E: no file");

    const command::ParsedCommand named =
        parse({"-MMD", "-c", "a.c", "-o", "o/a.o"});
    const vroom::OutputOptions &one = source(named, 0)->outputs;
    check(one.main == "o/a.o" && one.depfile == "o/a.d" &&
              !one.depfile_system_headers && one.depfile_targets.size() == 1 &&
              one.depfile_targets[0] == "o/a.o",
          "-MMD: beside the output, for the output");
    const command::ParsedCommand given =
        parse({"-MD", "-MF", "x.d", "-MTt", "-c", "a.c"});
    const vroom::OutputOptions &two = source(given, 0)->outputs;
    check(two.depfile == "x.d" && two.depfile_targets.size() == 1 &&
              two.depfile_targets[0] == "t",
          "-MF and -MT");
    const command::ParsedCommand unused = parse({"-MT", "t", "-c", "a.c"});
    check(unused.status == vroom::Status::Ok &&
              unused.diagnostics.all().size() == 1,
          "-MT alone is a warning");
}

void link_order()
{
    using Kind = vroom::LinkInputKind;
    const command::ParsedCommand parsed =
        parse({"a.o", "-Wl,--start-group,-lx", "b.c", "-Wl,--end-group",
               "-Wl,--no-as-needed", "-ly", "-Wl,-soname,s", "-Wl,-rpath",
               "-Wl,/r", "-Xlinker", "--gc-sections", "-shared", "-o", "l.so"});
    check(parsed.invocation() != nullptr, "a link");
    if (!parsed.invocation())
        return;
    const vroom::Invocation &invocation = *parsed.invocation();
    const std::optional<Kind> expected[] = {Kind::File,     Kind::GroupBegin,
                                     Kind::Library,  std::nullopt,
                                     Kind::GroupEnd, Kind::AsNeededOff,
                                     Kind::Library};
    check(invocation.inputs.size() == std::size(expected), "seven inputs");
    for (uint32_t i = 0; i < invocation.inputs.size() && i < std::size(expected);
         i++) {
        const auto *input =
            std::get_if<vroom::LinkInput>(&invocation.inputs[i]);
        check((input ? std::optional(input->kind) : std::nullopt) == expected[i],
              "link inputs keep their order");
    }
    const auto *elf =
        std::get_if<vroom::ElfLinkOptions>(&invocation.link.format);
    check(elf && elf->soname == "s", "a linker's value in the same -Wl");
    check(invocation.link.run_directories.size() == 1 &&
              invocation.link.run_directories[0] == "/r",
          "a linker's value in the next -Wl");
    check(invocation.link.collect_garbage == true, "-Xlinker");
    check(invocation.link.kind == vroom::LinkOutput::SharedLibrary &&
              invocation.link.output == "l.so",
          "-shared -o");
}

/* the same words mean the same to ld itself and behind -Wl, */
void linker_alone()
{
    constexpr std::array<std::string_view, 9> words = {
        "ld", "-shared", "--soname=s", "a.o", "-(", "-lx", "-)", "-rpath", "/r"};
    const command::ParsedCommand direct = command::parse(
        command::Dialect::GnuLinker,
        {.words = {words.data(), words.data() + words.size()},
         .directory = "/work",
         .default_target = "x86_64-linux-gnu"});
    const command::ParsedCommand passed =
        parse({"-shared", "-Wl,--soname=s", "a.o", "-Wl,-(", "-lx", "-Wl,-)",
               "-Wl,-rpath,/r"});
    check(direct.invocation() && passed.invocation(), "a link, twice");
    if (!direct.invocation() || !passed.invocation())
        return;
    const vroom::Invocation &one = *direct.invocation();
    const vroom::Invocation &other = *passed.invocation();
    check(one.link.kind == vroom::LinkOutput::SharedLibrary &&
              other.link.kind == one.link.kind &&
              one.link.run_directories.size() == 1 &&
              other.link.run_directories.size() == 1,
          "ld and -Wl, agree on the link");
    check(one.inputs.size() == 4 && other.inputs.size() == 4,
          "ld and -Wl, agree on how many inputs");
    for (uint32_t i = 0; i < one.inputs.size() && i < other.inputs.size(); i++) {
        const auto *a = std::get_if<vroom::LinkInput>(&one.inputs[i]);
        const auto *b = std::get_if<vroom::LinkInput>(&other.inputs[i]);
        check(a && b && a->kind == b->kind && a->text == b->text,
              "ld and -Wl, agree on each input");
    }
    check(!one.runtime.startup_files &&
              !one.runtime.default_libraries &&
              other.runtime.startup_files,
          "clang adds startup files, ld does not");

    /* ld makes an executable where clang makes a PIE */
    constexpr std::array<std::string_view, 4> plain = {"ld", "a.o", "-m",
                                                       "aarch64linux"};
    const command::ParsedCommand arm = command::parse(
        command::Dialect::GnuLinker,
        {.words = {plain.data(), plain.data() + plain.size()},
         .default_target = "x86_64-linux-gnu"});
    check(arm.invocation() &&
              arm.invocation()->link.kind == vroom::LinkOutput::Executable &&
              arm.invocation()->toolchain.target.architecture ==
                  vroom::Architecture::A64,
          "ld's own default, and -m");
    const command::ParsedCommand static_link =
        parse({"-static", "a.o", "-s", "-T", "x.ld", "-Lone", "-L", "two"});
    check(static_link.invocation() &&
              static_link.invocation()->link.kind ==
                  vroom::LinkOutput::StaticExecutable &&
              static_link.invocation()->link.stripped ==
                  vroom::Stripped::AllSymbols &&
              static_link.invocation()->link.library_directories.size() == 2 &&
              static_link.invocation()->link.library_directories[1] == "two",
          "what clang shares with ld is passed on");
}

void warnings()
{
    using vroom::WarningState;
    const command::ParsedCommand parsed =
        parse({"-c", "-Wall", "-Wno-unused", "-Werror", "-Werror=format",
               "-Wno-error=shadow", "-W", "a.c"});
    check(parsed.invocation() &&
              parsed.invocation()->diagnostics.warnings.size() == 6,
          "six choices of warnings");
    if (!parsed.invocation())
        return;
    const auto &all = parsed.invocation()->diagnostics.warnings;
    check(all[0].group == "all" && all[0].state == WarningState::On, "-Wall");
    check(all[1].group == "unused" && all[1].state == WarningState::Off,
          "-Wno-unused");
    check(all[2].group.empty() && all[2].state == WarningState::Error,
          "-Werror");
    check(all[3].group == "format" && all[3].state == WarningState::Error,
          "-Werror=format");
    check(all[4].group == "shadow" && all[4].state == WarningState::NotError,
          "-Wno-error=shadow");
    check(all[5].group == "extra", "-W is -Wextra");
}

void surroundings()
{
    const command::EnvironmentVariable epoch = {.name = "SOURCE_DATE_EPOCH",
                                                .value = "42"};
    const command::ParsedCommand dated = parse({"-c", "a.c"}, "clang", epoch);
    check(dated.invocation() && dated.invocation()->time == 42 &&
              dated.invocation()->directory == "/work" &&
              dated.invocation()->toolchain.resource_directory == "/vroom",
          "SOURCE_DATE_EPOCH, the directory, vroom's headers");
    const command::ParsedCommand clock = parse({"-c", "a.c"});
    check(clock.invocation() && clock.invocation()->time == 7, "the clock");
    const command::EnvironmentVariable path = {.name = "CPATH",
                                               .value = "x::y"};
    const command::ParsedCommand searched =
        parse({"-Ifirst", "-c", "a.c"}, "clang", path);
    check(searched.invocation() &&
              searched.invocation()->preprocessor.directories.size() == 4 &&
              searched.invocation()->preprocessor.directories[0].path ==
                  "first" &&
              searched.invocation()->preprocessor.directories[2].path == ".",
          "CPATH is behind -I");
    struct Variable {
        std::string_view name;
        vroom::IncludeKind kind;
    };
    for (const Variable &variable :
         {Variable{"C_INCLUDE_PATH", vroom::IncludeKind::SystemPlainC},
          Variable{"CPLUS_INCLUDE_PATH", vroom::IncludeKind::SystemCxx}}) {
        const command::ParsedCommand one = parse(
            {"-c", "a.c"}, "clang", {.name = variable.name, .value = "x:y"});
        const auto *given = one.invocation();
        check(given && given->preprocessor.directories.size() == 2 &&
                  given->preprocessor.directories[1].path == "y" &&
                  given->preprocessor.directories[1].kind == variable.kind,
              "C_INCLUDE_PATH and CPLUS_INCLUDE_PATH");
    }

    const command::ParsedCommand windows =
        parse({"--target=x86_64-pc-windows-msvc", "a.c"});
    check(windows.invocation() &&
              windows.invocation()->toolchain.target.abi ==
                  vroom::Abi::Microsoft &&
              std::holds_alternative<vroom::PeLinkOptions>(
                  windows.invocation()->link.format),
          "a Windows target");
}

void refusals()
{
    refuses({"-fbogus", "-c", "a.c"}, "unknown argument: '-fbogus'");
    refuses({"-fno-freestanding", "-c", "a.c"},
            "unknown argument: '-fno-freestanding'");
    refuses({"-fno-pic=2", "-c", "a.c"}, "unknown argument: '-fno-pic=2'");
    refuses({"-c", "a.c", "-o"},
            "argument to '-o' is missing (expected 1 value)");
    refuses({"-c", "a.c", "b.c", "-o", "x.o"},
            "cannot specify -o when generating multiple output files");
    refuses({"-std=", "-c", "a.c"},
            "argument to '-std=' is missing (expected 1 value)");
    refuses({"-fvisibility", "-c", "a.c"},
            "argument to '-fvisibility' is missing (expected 1 value)");
    refuses({"-fvisibilityhidden", "-c", "a.c"},
            "unknown argument: '-fvisibilityhidden'");
    refuses({"--nostdinc", "-c", "a.c"}, "unknown argument: '--nostdinc'");
    refuses({"-Wl,--bogus", "a.o"}, "unknown argument: '--bogus'");
    refuses({"a.o", "-shared", "-Wl,-rpath"},
            "argument to '-rpath' is missing (expected 1 value)");
    refuses({"-std=foo", "-c", "a.c"}, "invalid value 'foo' in '-std=foo'");
    refuses({"-std=c++20", "-c", "a.c"},
            "invalid argument '-std=c++20' not allowed with 'C'");
    refuses({"-x", "foo", "-c", "a.c"}, "language not recognized: 'foo'");
    refuses({"-ferror-limit=x", "-c", "a.c"},
            "invalid value 'x' in '-ferror-limit=x'");
    refuses({"--target=arm64-apple-macos14", "-Wl,-soname,x", "a.o"},
            "unsupported linker option for this target: it is for ELF files");
    refuses({}, "no input files");
}

/* what build systems read of a command that is not run as they think */
void check_precompiled_header_beside()
{
    constexpr std::array given = {
        vroom::GivenFile{.path = "/a.h.pch", .content = "VROOMPCH 1\n"},
        vroom::GivenFile{.path = "/b.h.gch", .content = "VROOMPCH 1\n"},
        vroom::GivenFile{.path = "/clang.h.pch", .content = "CPCH"}};
    vroom::Files files({.directory = "/", .given = given, .disk = false});
    vroom::Diagnostics none;

    command::ParsedCommand first =
        parse({"-c", "u.cc", "-imacros", "m.h", "-include", "/a.h", "-include",
               "c.h"});
    command::clang::precompiled_header_find(first, files, none);
    const vroom::PreprocessorOptions &options = first.invocation()->preprocessor;
    check(options.precompiled.path == "/a.h.pch" &&
              options.actions.size() == 2 && options.actions[0].text == "m.h" &&
              options.actions[1].text == "c.h",
          "F.pch is in the place of the first -include F");

    command::ParsedCommand gch = parse({"-c", "u.cc", "-include", "/b.h"});
    command::clang::precompiled_header_find(gch, files, none);
    check(gch.invocation()->preprocessor.precompiled.path == "/b.h.gch" &&
              none.all().empty(),
          "... or F.gch");

    /* (CMake makes a.h.pch so, with an old one still there) */
    command::ParsedCommand front_end = parse(
        {"-c", "u.cc", "-Xclang", "-include", "-Xclang", "/a.h"});
    command::clang::precompiled_header_find(front_end, files, none);
    check(front_end.invocation()->preprocessor.precompiled.path.empty() &&
              front_end.invocation()->preprocessor.actions.size() == 1,
          "none for an -include behind -Xclang");

    command::ParsedCommand foreign =
        parse({"-c", "u.cc", "-include", "/clang.h"});
    command::clang::precompiled_header_find(foreign, files, none);
    check(foreign.invocation()->preprocessor.precompiled.path.empty() &&
              foreign.invocation()->preprocessor.actions.size() == 1,
          "another compiler's is left alone");

    command::ParsedCommand named =
        parse({"-c", "u.cc", "-include-pch", "p.pch", "-include", "/a.h"});
    command::clang::precompiled_header_find(named, files, none);
    check(named.invocation()->preprocessor.precompiled.path == "p.pch" &&
              named.invocation()->preprocessor.actions.size() == 1 &&
              none.all().empty(),
          "-include-pch is before it");

    command::ParsedCommand later =
        parse({"-c", "u.cc", "-include", "c.h", "-include", "/a.h"});
    command::clang::precompiled_header_find(later, files, none);
    check(later.invocation()->preprocessor.precompiled.path.empty() &&
              later.invocation()->preprocessor.actions.size() == 2 &&
              none.all().size() == 1 &&
              none.all()[0].message ==
                  "precompiled header '/a.h.pch' was ignored because '-include "
                  "/a.h' is not first '-include'",
          "a later one is ignored, with clang's warning");
}

void answers()
{
    const command::ParsedCommand named = parse({"-print-prog-name=ld"});
    check(asks(named, command::Question::ProgramPath) &&
              named.query()->subject == "ld",
          "-print-prog-name");
    const command::ParsedCommand libgcc = parse({"-print-libgcc-file-name"});
    check(asks(libgcc, command::Question::FilePath) &&
              libgcc.query()->subject == "libgcc.a",
          "-print-libgcc-file-name");

    constexpr std::array given = {
        vroom::GivenFile{.path = "/a.c", .content = ""},
        vroom::GivenFile{.path = "/lib/two/libm.so", .content = ""}};
    vroom::Files files({.directory = "/", .given = given, .disk = false});
    constexpr std::array directories = {std::string_view("/lib/one"),
                                        std::string_view("/lib/two")};
    vroom::Toolchain toolchain;
    for (const std::string_view directory : directories)
        toolchain.library_directories.push_back(directory);
    common::Buffer text = {};
    command::clang::file_path_print(toolchain, "libm.so", files, text);
    command::clang::file_path_print(toolchain, "no.a", files, text);
    check(std::string_view(text.p, text.n) == "/lib/two/libm.so\nno.a\n",
          "a file's path, or its name");

    const command::ParsedCommand option =
        parse({"-c", "/a.c", "/Qoption", "-lm"});
    vroom::Diagnostics diagnostics;
    check(command::clang::inputs_check(*option.invocation(), files,
                                       diagnostics) == vroom::Status::Failed &&
              diagnostics.all().size() == 1 &&
              diagnostics.all()[0].message ==
                  "no such file or directory: '/Qoption'",
          "an input that is not there, of a compile that does not read it");

    vroom::Plan plan;
    plan.compiles.push_back({.source = {.path = "a.c"}});
    constexpr std::array inputs = {
        vroom::PlannedLinkInput(vroom::LinkInput{.text = "/crt 1.o"}),
        vroom::PlannedLinkInput(vroom::CompiledInput{}),
        vroom::PlannedLinkInput(
            vroom::LinkInput{.kind = vroom::LinkInputKind::AsNeededOn}),
        vroom::PlannedLinkInput(vroom::LinkInput{
            .kind = vroom::LinkInputKind::Library, .text = "m"})};
    plan.link = vroom::LinkJob{
        .options = {.output = "a.out",
                    .kind = vroom::LinkOutput::PositionIndependentExecutable},
        .inputs = inputs,
        .system_library_directories = directories,
        .dynamic_linker = "/lib/ld.so"};
    text.n = 0;
    command::clang::link_print(plan, text);
    check(std::string_view(text.p, text.n) ==
              " ld.vlink -pie -dynamic-linker /lib/ld.so -o a.out -L/lib/one "
              "-L/lib/two \"/crt 1.o\" a.c.o --as-needed -lm\n",
          "a link as ld's command");
    common::buffer_release(&text);
}

void more_questions()
{
    for (const command::ParsedCommand &given :
         {parse({"-c", "a.cc", "-fpermissive"}),
          parse({"-c", "a.cc", "-fno-permissive"})})
        check(given.status == vroom::Status::Ok &&
                  given.diagnostics.all().empty(),
              "-fpermissive is taken in silence");
    for (const command::ParsedCommand &given :
         {parse({"-E", "-"}), parse({"-dM", "-", "-E"})})
        check(given.status == vroom::Status::Ok &&
                  std::holds_alternative<vroom::COptions>(
                      source(given, 0)->language),
              "-E reads its standard input as C");
    refuses({"-c", "-"},
            "-E or -x required when input is from standard input");
    const command::ParsedCommand version = parse({"--version"});
    check(version.status == vroom::Status::Ok && !version.invocation() &&
              asks(version, command::Question::Version),
          "--version needs no input");
    check(asks(parse({"-dumpversion"}), command::Question::VersionNumber),
          "makefiles read the version alone");
    for (const std::string_view word :
         {"-print-resource-dir", "--print-resource-dir"})
        check(asks(parse({word}), command::Question::ResourceDirectory),
              "one dash or two, by one row");
    check(parse({"-stdlib=", "-c", "a.c"}).status == vroom::Status::Ok,
          "clang takes an empty -stdlib=");
    check(parse({"-march=", "-c", "a.c"}).status == vroom::Status::Ok,
          "clang takes an empty -march=");
    const command::ParsedCommand jobs = parse({"-###", "-c", "a.c"});
    check(jobs.print_jobs && !jobs.run_jobs && jobs.invocation(), "-###");

    common::Buffer help = {};
    command::clang::help_print(help);
    const std::string_view text = {help.p, help.n};
    check(text.find("-fvisibility=KIND") != text.npos &&
              text.find(": default, hidden, internal, protected") != text.npos,
          "--help lists a value's names from their table");
    common::buffer_release(&help);
}

/* ---- response files ---- */

constexpr auto response_files = std::to_array<vroom::GivenFile>({
    {.path = "outer",
     .content = "-c  'a b.c'\n\"-DX=\\\"q\\\"\" @inner '' \\-O2 x\"y z\"\n"},
    {.path = "inner", .content = "\t-g\r\n@missing"},
    {.path = "itself", .content = "@itself"},
});

void response_files_are_read()
{
    vroom::Files files(
        {.directory = "/work", .given = response_files, .disk = false});
    vroom::Storage storage;
    vroom::Diagnostics diagnostics;
    common::Owned<common::vector<std::string_view>> words;
    static constexpr auto given =
        std::to_array<std::string_view>({"@inner", "first", "@outer", "@"});
    static constexpr auto expected = std::to_array<std::string_view>(
        {"@inner", "first", "-c", "a b.c", "-DX=\"q\"", "-g", "@missing", "",
         "-O2", "xy z", "@"});
    check(command::response_files_expand(command::Dialect::Clang, given, files,
                                         storage, diagnostics, words) ==
                  vroom::Status::Ok &&
              words.size() == expected.size(),
          "a response file and one in it");
    for (size_t i = 0; i < words.size() && i < expected.size(); i++)
        check(words[i] == expected[i], "a response file's word");

    static constexpr auto endless =
        std::to_array<std::string_view>({"clang", "@itself"});
    check(command::response_files_expand(command::Dialect::Clang, endless,
                                         files, storage, diagnostics, words) ==
                  vroom::Status::Failed &&
              diagnostics.has_error(),
          "a response file in itself");
}

/* ---- messages as text ---- */

void prints(const vroom::Diagnostic &diagnostic,
            const command::Presentation &look, std::string_view expected,
            common::VspanRange<const vroom::DiagnosticSource> sources = {})
{
    vroom::Diagnostics diagnostics;
    for (const vroom::DiagnosticSource &source : sources)
        diagnostics.source_add(source);
    diagnostics.add(diagnostic);
    common::Buffer text = {};
    command::diagnostics_print(diagnostics, {}, look,
                                      {.program = "v"}, text);
    const std::string_view made = {text.p, text.n};
    if (made != expected) {
        fprintf(stderr, "clang-command-test: failed: printed:\n%.*s",
                static_cast<int>(made.size()), made.data());
        failures++;
    }
    common::buffer_release(&text);
}

void messages_are_printed()
{
    prints({.message = "no input files"}, {}, "v: error: no input files\n");
    static constexpr auto from = std::to_array<vroom::SourceLocation>(
        {{.path = "b.h", .line = 2, .column = 1, .source = 2, .offset = 1},
         {.path = "a.c", .line = 1, .column = 1, .source = 1}});
    static constexpr auto sources = std::to_array<vroom::DiagnosticSource>(
        {{.path = "a.c", .text = "#include \"b.h\"\n"},
         {.path = "b.h",
          .text = "\n#include \"c.h\"\n",
          .included_from = from[1]},
         {.path = "c.h",
          .text = "\n\n\tf(\"\xc3\xa5\", b);\n",
          .included_from = from[0]}});
    /* the mark stands under the text: a tab is wider than a byte, and a
       character of two bytes is not */
    static constexpr std::string_view line = "\tf(\"\xc3\xa5\", b);";
    static constexpr auto ranges = std::to_array<vroom::DiagnosticRange>(
        {{.range = {.begin = {.path = "c.h",
                              .line = 3,
                              .column = 2,
                              .source = 3,
                              .offset = 3},
                    .end_line = 3,
                    .end_column = 3,
                    .end_offset = 4}}});
    static constexpr auto fixes = std::to_array<vroom::DiagnosticFix>(
        {{.range = {.begin = {.path = "c.h",
                              .line = 3,
                              .column = 10,
                              .source = 3,
                              .offset = 11},
                    .end_line = 3,
                    .end_column = 11,
                    .end_offset = 12},
          .replacement = "bb"}});
    const vroom::Diagnostic whole = {
        .severity = vroom::Severity::Warning,
        .message = "odd",
        .group = "odd-one",
        .raised_to_error = true,
        .location = {.path = "c.h",
                     .line = 3,
                     .column = 10,
                     .source = 3,
                     .offset = 11},
        .included_from = from,
        .source_line = line,
        .ranges = ranges,
        .fixes = fixes};
    prints(whole, {},
           "In file included from a.c:1:\n"
           "In file included from b.h:2:\n"
           "c.h:3:10: warning: odd [-Werror,-Wodd-one]\n"
           "    3 |         f(\"\xc3\xa5\", b);\n"
           "      |         ~      ^\n"
           "      |                bb\n",
           sources);
    prints(whole, {.source_lines = false},
           "In file included from a.c:1:\n"
           "In file included from b.h:2:\n"
           "c.h:3:10: warning: odd [-Werror,-Wodd-one]\n",
           sources);

    vroom::Diagnostics two;
    two.add({.severity = vroom::Severity::Warning, .message = "w"});
    two.add({.severity = vroom::Severity::Error, .message = "e"});
    two.add({.severity = vroom::Severity::Error, .message = "e"});
    command::Totals totals;
    command::totals_add(two, totals);
    common::Buffer text = {};
    command::totals_print(totals, text);
    check(std::string_view(text.p, text.n) ==
              "1 warning and 2 errors generated.\n",
          "how many there were");
    common::buffer_release(&text);
}

} // namespace

int main()
{
    codegen();
    math();
    machine();
    native();
    arm64_names();
    arm64_host();
    optimizations();
    expected_diagnostics();
    not_implemented();
    output_names();
    emulations();
    presentation();
    check_precompiled_header_beside();
    answers();
    more_questions();
    developer();
    linker_options();
    languages();
    language_options();
    rust();
    generated();
    sysroot_directories();
    macos_versions();
    header_directories();
    preprocessing();
    outputs();
    link_order();
    linker_alone();
    warnings();
    surroundings();
    refusals();
    questions();
    response_files_are_read();
    messages_are_printed();
    return failures != 0;
}
