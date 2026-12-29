/*
 * gnu-linker.cpp: GNU ld's command line to an invocation
 * (command/gnu-linker.h), and its words for clang (gnu-linker-reading.h).
 */
#include "command/gnu-linker.h"

#include "gnu-linker-options.h"
#include "gnu-linker-reading.h"
#include "target-triple.h"
#include "text.h"

namespace command::gnu_linker
{

using vroom::Severity;

void word_read(Reading &reading, std::string_view word)
{
    if (reading.waiting) {
        const Option<Reading> *option = reading.waiting;
        reading.waiting = nullptr;
        if (option->apply)
            option->apply(reading,
                          {.word = reading.waiting_word, .value = word});
        return;
    }
    if (!word.starts_with('-')) {
        reading.invocation.inputs.push_back(
            vroom::LinkInput{.kind = LinkInputKind::File, .text = word});
        return;
    }
    const std::string_view one_dash =
        word.starts_with("--") ? text_after(word, 1) : word;
    OptionMatch<Reading> match = options.match(one_dash);
    match.argument.word = word; /* as written, for messages */
    if (!match.option) {
        reading.unknown_refuse(word);
    } else if (match.value == ValuePlace::Missing) {
        reading.value_missing(word);
    } else if (match.value == ValuePlace::NextWord) {
        reading.waiting = match.option;
        reading.waiting_word = word;
    } else if (match.option->apply) {
        match.option->apply(reading, match.argument);
    }
}

static vroom::LinkFormat format_make(Reading &reading,
                                     const vroom::Target &target)
{
    const vroom::ElfLinkOptions &elf = reading.elf;
    switch (target.system) {
    case vroom::System::Linux:
    case vroom::System::None:
        return elf;
    case vroom::System::Darwin:
    case vroom::System::Windows:
    case vroom::System::Wasi:
    case vroom::System::Emscripten:
        break;
    }
    if (!elf.soname.empty() || !elf.version_scripts.empty() ||
        !elf.linker_script.empty() || !elf.dynamic_linker.empty() ||
        !reading.wrapped_symbols.empty() || !elf.build_id.empty())
        reading.report(Severity::Error, "err_drv_unsupported_opt_for_target",
                       {"unsupported linker option for this target: it is for "
                        "ELF files"});
    if (target.system == vroom::System::Darwin)
        return vroom::MachLinkOptions{};
    if (target.system == vroom::System::Windows)
        return reading.pe;
    return vroom::WasmLinkOptions{};
}

void finish(Reading &reading, const vroom::Target &target)
{
    if (reading.waiting)
        reading.value_missing(reading.waiting_word);
    vroom::Storage &storage = reading.invocation.storage;
    vroom::LinkOptions &link = reading.invocation.link;
    link.required_symbols =
        storage.array_copy<std::string_view>(reading.required_symbols);
    reading.elf.version_scripts =
        storage.array_copy<std::string_view>(reading.version_scripts);
    reading.elf.dynamic_lists =
        storage.array_copy<std::string_view>(reading.dynamic_lists);
    reading.elf.dynamic_symbols =
        storage.array_copy<std::string_view>(reading.dynamic_symbols);
    reading.elf.excluded_archives =
        storage.array_copy<std::string_view>(reading.excluded_archives);
    reading.elf.wrapped_symbols =
        storage.array_copy<std::string_view>(reading.wrapped_symbols);
    if (reading.architecture && *reading.architecture != target.architecture &&
        reading.invocation.action == vroom::Action::Link)
        reading.report(Severity::Error, "err_ld_emulation_not_target",
                       {"the linker's '-m' names another processor than the "
                        "target's"});
    if (link.output.empty())
        link.output = "a.out";
    link.kind = reading.kind.value_or(LinkOutput::Executable);
    link.library_directories =
        storage.array_copy<std::string_view>(reading.library_directories);
    link.run_directories =
        storage.array_copy<std::string_view>(reading.run_directories);
    link.format = format_make(reading, target);
}

ParsedCommand parse(const CommandLine &line)
{
    ParsedCommand command;
    List<std::string_view> words;
    command_begin(command, line, words);
    Reading reading(command);
    for (size_t i = 1; i < words.size(); i++)
        word_read(reading, words[i]);
    vroom::Invocation &invocation = *command.invocation();
    vroom::ToolchainRequest &toolchain = invocation.toolchain;
    invocation.runtime = {.startup_files = false, .default_libraries = false};
    if (reading.question && invocation.inputs.empty()) {
        command_ask(reading, *reading.question, line.default_target);
    } else {
        if (!target_triple_parse(line.default_target, toolchain.target))
            reading.report(
                Severity::Error, "err_target_unknown_triple",
                {"unknown target triple '", line.default_target, "'"});
        if (reading.architecture) {
            toolchain.target.architecture = *reading.architecture;
            toolchain.target.system = vroom::System::Linux;
            toolchain.target.abi = vroom::Abi::Itanium;
        }
        finish(reading, toolchain.target);
        /* a linker knows no loader's path of its own; its caller says it */
        if (auto *elf = std::get_if<vroom::ElfLinkOptions>(
                &reading.invocation.link.format);
            elf && elf->dynamic_linker.empty())
            elf->interpreted = false;
        if (invocation.inputs.empty())
            reading.report(Severity::Error, "err_drv_no_input_files",
                           {"no input files"});
    }
    command_end(command);
    return command;
}

} // namespace command::gnu_linker
