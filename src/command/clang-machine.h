/*
 * clang-machine.h: the -m options of the clang and gcc command line: what the
 * code may use of the processor and its system.
 *
 * Their own table, as the -f options have: a row has the name alone.  How to
 * add one is said in clang-options.h.
 * Boundary: a word that begins with -m is looked for here and nowhere else.
 * Whether the target has the option is asked after the last word (clang.cpp),
 * when the target is known.  Included by clang.cpp alone.
 */
#ifndef VCC_COMMAND_CLANG_MACHINE_H
#define VCC_COMMAND_CLANG_MACHINE_H

#include "clang-reading.h"
#include "text.h"

namespace command::clang
{

using vroom::BranchProtection;
using vroom::CodegenSettings;
using vroom::StackGuard;
using vroom::Target;

static void cpu(Reading &reading, const Argument &argument)
{
    reading.toolchain().target.cpu = argument.value;
}

static void tuning(Reading &reading, const Argument &argument)
{
    reading.toolchain().target.tuning = argument.value;
}

static void system_version(Reading &reading, const Argument &argument)
{
    reading.toolchain().target.system_version = argument.value;
}

/* -municode: main is wmain, and the headers' names are the wide ones */
static void unicode(Reading &reading, const Argument & /*argument*/)
{
    reading.runtime().wide_entry = true;
    reading.macros.push_back(
        {.kind = vroom::MacroActionKind::Define, .text = "UNICODE"});
}

template <bool Console>
static void console(Reading &reading, const Argument & /*argument*/)
{
    reading.linker.pe.console = Console;
}

static constexpr std::array code_models = {
    ValueName{"small", vroom::CodeModel::Small},
    ValueName{"tiny", vroom::CodeModel::Tiny},
    ValueName{"kernel", vroom::CodeModel::Kernel},
    ValueName{"medium", vroom::CodeModel::Medium},
    ValueName{"large", vroom::CodeModel::Large}};

static constexpr std::array return_thunks = {ValueName{"keep", false},
                                             ValueName{"thunk-extern", true}};

static constexpr std::array guard_places = {
    ValueName{"global", vroom::StackGuardPlace::Global},
    ValueName{"tls", vroom::StackGuardPlace::ThreadLocal},
    ValueName{"sysreg", vroom::StackGuardPlace::SystemRegister}};

static void guard_offset(Reading &reading, const Argument &argument)
{
    const bool negative = argument.value.starts_with('-');
    int32_t offset = 0;
    if (!number_parse(text_after(argument.value, negative), offset)) {
        reading.value_refuse(argument);
        return;
    }
    reading.stack_guard().offset = negative ? -offset : offset;
}

/* none, standard, or a list with "+": bti, gcs, pac-ret and its leaf, b-key */
static void branch_protection(Reading &reading, const Argument &argument)
{
    static constexpr std::array<std::string_view, 6> parts = {
        "standard", "bti", "gcs", "pac-ret", "leaf", "b-key"};
    std::string_view rest = argument.value;
    while (!rest.empty() && argument.value != "none") {
        const std::string_view part = text_cut(rest, '+');
        bool known = false;
        for (const std::string_view one : parts)
            known = known || one == part;
        if (!known) {
            reading.value_refuse(argument);
            return;
        }
    }
    not_implemented<Unimplemented::BranchProtectionA64>(
        reading, {.word = argument.word, .on = argument.value != "none"});
}

/* the x86-64 processor's features, as -mNAME and -mno-NAME */
static constexpr auto x86_features =
    std::to_array<std::string_view>({"adx",
                                     "aes",
                                     "amx-avx512",
                                     "amx-bf16",
                                     "amx-complex",
                                     "amx-fp16",
                                     "amx-fp8",
                                     "amx-int8",
                                     "amx-movrs",
                                     "amx-tile",
                                     "apxf",
                                     "avx",
                                     "avx10.1",
                                     "avx10.2",
                                     "avx2",
                                     "avx512bf16",
                                     "avx512bitalg",
                                     "avx512bmm",
                                     "avx512bw",
                                     "avx512cd",
                                     "avx512dq",
                                     "avx512f",
                                     "avx512fp16",
                                     "avx512ifma",
                                     "avx512vbmi",
                                     "avx512vbmi2",
                                     "avx512vl",
                                     "avx512vnni",
                                     "avx512vp2intersect",
                                     "avx512vpopcntdq",
                                     "avxifma",
                                     "avxneconvert",
                                     "avxvnni",
                                     "avxvnniint16",
                                     "avxvnniint8",
                                     "bmi",
                                     "bmi2",
                                     "cldemote",
                                     "clflushopt",
                                     "clwb",
                                     "clzero",
                                     "cmpccxadd",
                                     "crc32",
                                     "cx16",
                                     "enqcmd",
                                     "f16c",
                                     "fma",
                                     "fma4",
                                     "fsgsbase",
                                     "fxsr",
                                     "gfni",
                                     "hreset",
                                     "invpcid",
                                     "kl",
                                     "lvi-cfi",
                                     "lwp",
                                     "lzcnt",
                                     "mmx",
                                     "movbe",
                                     "movdir64b",
                                     "movdiri",
                                     "movrs",
                                     "mwaitx",
                                     "pclmul",
                                     "pconfig",
                                     "pku",
                                     "popcnt",
                                     "prefetchi",
                                     "prfchw",
                                     "ptwrite",
                                     "raoint",
                                     "rdpid",
                                     "rdpru",
                                     "rdrnd",
                                     "rdseed",
                                     "rtm",
                                     "sahf",
                                     "serialize",
                                     "sgx",
                                     "sha",
                                     "sha512",
                                     "shstk",
                                     "sm3",
                                     "sm4",
                                     "sse",
                                     "sse2",
                                     "sse3",
                                     "sse4.1",
                                     "sse4.2",
                                     "sse4a",
                                     "ssse3",
                                     "tbm",
                                     "tsxldtrk",
                                     "uintr",
                                     "usermsr",
                                     "vaes",
                                     "vpclmulqdq",
                                     "vzeroupper",
                                     "waitpkg",
                                     "wbnoinvd",
                                     "widekl",
                                     "x87",
                                     "xop",
                                     "xsave",
                                     "xsavec",
                                     "xsaveopt",
                                     "xsaves"});

/* any other -m word */
static void x86_feature(Reading &reading, const Argument &argument)
{
    std::string_view name = argument.value;
    const bool off = name.starts_with("no-");
    if (off)
        name = text_after(name, 3);
    /* (gcc's names for two of them: "sse4" is all of SSE 4) */
    if (name == "sse4")
        name = off ? "sse4.1" : "sse4.2";
    else if (name == "80387")
        name = "x87";
    for (const std::string_view feature : x86_features) {
        if (feature != name)
            continue;
        reading.cpu_features.push_back(
            reading.invocation.storage.text_join({off ? "-" : "+", feature}));
        reading.x86_word = argument.word;
        return;
    }
    reading.unknown_refuse(argument.word);
}

static constexpr OptionTable machine(
    "-m",
    std::to_array<Option<Reading>>({
        Row::equals_or_empty("arch", cpu, "CPU", "Use what CPU has"),
        Row::equals_or_empty("cpu", cpu),
        Row::equals_or_empty("tune", tuning, "CPU", "Schedule for CPU"),
        Row::flag("64", nullptr), /* there is no other */
        Row::equals("macos-version-min", system_version, "VERSION",
                    "The oldest macOS the program runs on"),
        Row::equals("macosx-version-min", system_version),
        Row::flag("unicode", unicode, "A Windows program with wide names"),
        Row::flag("windows", console<false>,
                  "A Windows program without a console"),
        Row::flag("console", console<true>, "A Windows program with a console"),
        Row::toggle(
            "ms-bitfields",
            toggle<&R::family, &vroom::CFamilyOptions::microsoft_bitfields>,
            "Lay bit-fields out as Microsoft's compiler does"),
        one_of<&R::settings, &CodegenSettings::code_model, code_models>(
            "cmodel", "MODEL", "How far apart code and data may be"),
        Row::toggle("strict-align",
                    toggle<&R::settings, &CodegenSettings::strict_alignment>,
                    "No unaligned access"),
        Row::flag(
            "general-regs-only",
            set<&R::settings, &CodegenSettings::general_registers_only, true>,
            "Use no vector or floating-point register"),
        Row::toggle("red-zone",
                    toggle<&R::settings, &CodegenSettings::red_zone>,
                    "Functions use the red zone"),
        one_of<&R::branches, &BranchProtection::return_thunks, return_thunks>(
            "function-return", "HOW", "How functions return"),
        Row::toggle("retpoline-external-thunk",
                    toggle<&R::branches, &BranchProtection::call_thunks>),
        Row::flag(
            "indirect-branch-cs-prefix",
            set<&R::branches, &BranchProtection::thunk_calls_padded, true>),
        Row::equals("branch-protection", branch_protection),
        one_of<&R::stack_guard, &StackGuard::place, guard_places>(
            "stack-protector-guard", "PLACE",
            "Where the stack protector's value is"),
        Row::equals("stack-protector-guard-reg",
                    text<&R::stack_guard, &StackGuard::register_name>),
        Row::equals("stack-protector-guard-symbol",
                    text<&R::stack_guard, &StackGuard::symbol>),
        Row::equals("stack-protector-guard-offset", guard_offset),
        /* options of LLVM's own parts, which are not here */
        Row::separate("llvm", nullptr),
        Row::joined("", x86_feature, "[no-]FEATURE",
                    "Use a feature of the x86-64 processor"),
    }));

} // namespace command::clang
#endif
