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

/* (-march= and -mcpu=: the names of one are not all the other's) */
template <std::optional<std::string_view> Reading::*Name>
static void cpu(Reading &reading, const Argument &argument)
{
    reading.*Name = argument.value;
    reading.toolchain().target.cpu = argument.value;
}

static void tuning(Reading &reading, const Argument &argument)
{
    reading.tuning_name = argument.value;
    reading.toolchain().target.tuning = argument.value;
}

static void system_version(Reading &reading, const Argument &argument)
{
    reading.toolchain().target.system_version = argument.value;
    reading.system_version_word = argument.word;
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

/* any other -m word: a feature of some processor.  Whether the target's has it
   is asked when the target is known */
static void processor_feature(Reading &reading, const Argument &argument)
{
    using vroom::Architecture;
    std::string_view name = argument.value;
    const bool off = name.starts_with("no-");
    if (off)
        name = text_after(name, 3);
    /* (gcc's names for two of them: "sse4" is all of SSE 4) */
    if (name == "sse4")
        name = off ? "sse4.1" : "sse4.2";
    else if (name == "80387")
        name = "x87";
    if (!vroom::processor_feature_known(Architecture::X64, name) &&
        !vroom::processor_feature_known(Architecture::Wasm32, name)) {
        reading.unknown_refuse(argument.word);
        return;
    }
    reading.cpu_features.push_back(
        reading.invocation.storage.text_join({off ? "-" : "+", name}));
    reading.feature_words.push_back(argument.word);
}

/* cc1's option: LLVM's name of a feature, behind all that the driver's options
   say, wherever it stands */
static void target_feature(Reading &reading, const Argument &argument)
{
    if (argument.value.starts_with('+') || argument.value.starts_with('-'))
        reading.target_features.push_back(argument.value);
    else
        reading.value_refuse(argument);
}

/* on x86-64 it stands for features, and a later word may turn one on again */
static constexpr std::string_view general_registers_word =
    "-mgeneral-regs-only";
static void general_registers_only(Reading &reading,
                                   const Argument & /*argument*/)
{
    reading.settings().general_registers_only = true;
    static constexpr auto off =
        std::to_array<std::string_view>({"-x87", "-mmx", "-sse"});
    for (const std::string_view feature : off) {
        reading.cpu_features.push_back(feature);
        reading.feature_words.push_back(general_registers_word);
    }
}

/* x86-64 computes in SSE registers; clang refuses "387" there too */
static void float_unit(Reading &reading, const Argument &argument)
{
    if (argument.value != "sse")
        reading.value_refuse(argument);
}

/* the vectorizer's width, which it chooses by the processor otherwise */
static void vector_width(Reading &reading, const Argument &argument)
{
    uint32_t &bits = reading.toolchain().target.vector_bits;
    if (argument.value == "none")
        bits = 512; /* no wish for less */
    else if (!number_parse(argument.value, bits))
        reading.value_refuse(argument);
}

/* a program that is run once, or one whose functions are called */
static void execution_model(Reading &reading, const Argument &argument)
{
    if (argument.value != "command" && argument.value != "reactor")
        reading.value_refuse(argument);
    reading.runtime().is_reactor = argument.value == "reactor";
}

/* LLVM's own options.  Two are how emcc asks for a kind of exceptions */
static void llvm_option(Reading &reading, const Argument &argument)
{
    if (argument.value == "-wasm-enable-sjlj") {
        reading.cpu_features.push_back("+exception-handling");
        reading.feature_words.push_back(argument.value);
    } else if (argument.value == "-enable-emscripten-cxx-exceptions") {
        reading.report(vroom::Severity::Error, "err_not_implemented",
                       {"exceptions through JavaScript are not supported: use "
                        "-fwasm-exceptions"});
    }
}

static constexpr OptionTable machine(
    "-m",
    std::to_array<Option<Reading>>({
        Row::equals_or_empty("arch", cpu<&R::architecture_name>, "CPU",
                             "Use what CPU has"),
        Row::equals_or_empty("cpu", cpu<&R::processor_name>),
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
        Row::flag("mark-bti-property",
                  set<&R::assembler,
                      &vroom::AssemblerOptions::branch_targets_marked, true>),
        Row::flag("general-regs-only", general_registers_only,
                  "Use no vector or floating-point register"),
        /* (atomics are inline instructions, and a leaf function has no frame) */
        Row::toggle("outline-atomics", nullptr),
        Row::toggle("omit-leaf-frame-pointer", nullptr),
        /* (no pass moves repeated code into functions of its own) */
        Row::flag("no-outline", nullptr),
        /* (branches are not padded: an old processor's defect) */
        Row::flag("branches-within-32B-boundaries", nullptr),
        Row::flag("relax-all", nullptr),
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
        Row::separate("llvm", llvm_option),
        Row::equals("fpmath", float_unit),
        Row::equals("prefer-vector-width", vector_width),
        Row::equals("exec-model", execution_model, "command|reactor",
                    "WebAssembly: a program, or functions to call"),
        Row::joined("", processor_feature, "[no-]FEATURE",
                    "Use a feature of the processor"),
    }));

} // namespace command::clang
#endif
