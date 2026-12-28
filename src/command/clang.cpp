/*
 * clang.cpp: a clang or gcc command line to an invocation (command/clang.h).
 *
 * Two steps.  The words are read once, in order: an option by its row in
 * clang-options.h, anything else as an input.  Then finish() decides what
 * depends on more than one word: the target, each output's name, whether a
 * -std fits its source.
 */
#include "clang-features.h"
#include "clang-options.h"
#include "clang-reading.h"
#include "target-triple.h"
#include "text.h"

namespace command::clang
{

using vroom::Action;
using vroom::Severity;
using vroom::SourceInput;

void Reading::report(Severity severity, std::string_view id,
                     std::initializer_list<std::string_view> parts)
{
    common::Buffer message = {};
    for (const std::string_view part : parts)
        common::buffer_append(&message, part.data(), part.size());
    command.diagnostics.add(
        {.severity = severity, .id = id, .message = {message.p, message.n}});
    common::buffer_release(&message);
}

/* ---- inputs ---- */

static std::string_view file_name(std::string_view path)
{
    const size_t slash = path.rfind('/');
    return slash == path.npos ? path : text_after(path, slash + 1);
}

/* the path without its extension */
static std::string_view stem(std::string_view path)
{
    const size_t dot = file_name(path).rfind('.');
    if (dot == path.npos || !dot)
        return path;
    return text_first(path, path.size() - file_name(path).size() + dot);
}

static constexpr std::array suffixes = {
    ValueName{".c", InputLanguage::C},
    ValueName{".cc", InputLanguage::Cxx},
    ValueName{".cp", InputLanguage::Cxx},
    ValueName{".cpp", InputLanguage::Cxx},
    ValueName{".cxx", InputLanguage::Cxx},
    ValueName{".c++", InputLanguage::Cxx},
    ValueName{".C", InputLanguage::Cxx},
    ValueName{".CPP", InputLanguage::Cxx},
    ValueName{".rs", InputLanguage::Rust},
    ValueName{".s", InputLanguage::Assembler},
    ValueName{".S", InputLanguage::AssemblerWithPreprocessor}};

/* BySuffix: no source, so the linker's */
static InputLanguage language_of(const Reading &reading, std::string_view path)
{
    if (reading.language != InputLanguage::BySuffix)
        return reading.language;
    const std::string_view suffix = text_after(path, stem(path).size());
    const InputLanguage *known = value_find(suffixes, suffix);
    if (!known)
        return InputLanguage::BySuffix;
    return *known == InputLanguage::C && reading.cxx_program
               ? InputLanguage::Cxx
               : *known;
}

/* the alternative alone: its options are known after the last word */
static vroom::LanguageOptions language_options(InputLanguage language)
{
    switch (language) {
    case InputLanguage::Cxx:
        return vroom::CxxOptions{};
    case InputLanguage::Rust:
        return vroom::RustOptions{};
    case InputLanguage::Assembler:
        return vroom::AssemblerOptions{};
    case InputLanguage::AssemblerWithPreprocessor:
        return vroom::AssemblerOptions{.preprocessed = true};
    case InputLanguage::C:
    case InputLanguage::BySuffix:
        break;
    }
    return vroom::COptions{};
}

static void input_read(Reading &reading, std::string_view word)
{
    const InputLanguage language = language_of(reading, word);
    if (language != InputLanguage::BySuffix)
        reading.invocation.inputs.push_back(
            SourceInput{.path = word, .language = language_options(language)});
    else if (word == "-")
        reading.report(Severity::Error, "err_drv_unknown_stdin_type",
                       {"-E or -x required when input is from standard input"});
    else
        reading.invocation.inputs.push_back(vroom::LinkInput{.text = word});
}

/* ---- the words ---- */

/* a -f word is looked for among the features alone */
static_assert(!options.has_any(features.prefix()));

/* which of `options` the command has */
using Given = OptionSet<options.all().size()>;

static void words_read(Reading &reading,
                       common::VspanRange<const std::string_view> words,
                       Given &given)
{
    bool only_inputs = false; /* behind "--" */
    for (size_t i = 1; i < words.size(); i++) {
        const std::string_view word = words[i];
        if (only_inputs || word == "-" || !word.starts_with('-')) {
            if (word.starts_with('@') && !only_inputs)
                reading.command.status = vroom::unimplemented(
                    reading.command.diagnostics, "reading a response file");
            else
                input_read(reading, word);
            continue;
        }
        if (word == "--") {
            only_inputs = true;
            continue;
        }
        const bool is_feature = word.starts_with(features.prefix());
        OptionMatch<Reading> match =
            is_feature ? features.match(word) : options.match(word);
        if (!match.option) {
            reading.report(Severity::Error, "err_drv_unknown_argument",
                           {"unknown argument: '", word, "'"});
            continue;
        }
        if (match.value == ValuePlace::NextWord && i + 1 < words.size()) {
            match.argument.value = words[++i];
        } else if (match.value != ValuePlace::InWord) {
            reading.report(
                Severity::Error, "err_drv_missing_argument",
                {"argument to '", word, "' is missing (expected 1 value)"});
            continue;
        }
        if (!is_feature)
            given.add(match.id);
        if (match.option->apply)
            match.option->apply(reading, match.argument);
    }
    linker_words_end(reading);
}

/* ---- the environment ---- */

static void environment_read(Reading &reading, const CommandLine &line)
{
    vroom::Storage &storage = reading.invocation.storage;
    reading.invocation.time = line.now;
    for (const EnvironmentVariable &variable : line.environment) {
        if (variable.name == "SOURCE_DATE_EPOCH") {
            if (!number_parse(variable.value, reading.invocation.time))
                reading.report(Severity::Error, "err_drv_invalid_value",
                               {"environment variable 'SOURCE_DATE_EPOCH' ('",
                                variable.value, "') must be a number"});
        } else if (variable.name == "CPATH" && !variable.value.empty()) {
            /* as -I, behind the command's own; an empty part is "." */
            std::string_view rest = storage.text_copy(variable.value);
            while (true) {
                const size_t colon = rest.find(':');
                const std::string_view part = text_first(rest, colon);
                reading.directories.push_back(
                    {.kind = vroom::IncludeKind::User,
                     .path = part.empty() ? "." : part});
                if (colon == rest.npos)
                    break;
                rest.remove_prefix(colon + 1);
            }
        }
    }
}

/* ---- after the last word ---- */

static std::string_view join(vroom::Storage &storage, std::string_view a,
                             std::string_view b)
{
    common::Buffer text = {};
    common::buffer_append(&text, a.data(), a.size());
    common::buffer_append(&text, b.data(), b.size());
    const std::string_view kept = storage.text_copy({text.p, text.n});
    common::buffer_release(&text);
    return kept;
}

static std::string_view output_extension(Action action)
{
    return action == Action::Assembly ? ".s" : ".o";
}

/* the names of the files that one source's compile writes.  `sources`: how
   many the command has */
static void outputs_name(Reading &reading, SourceInput &source,
                         uint32_t sources)
{
    vroom::Storage &storage = reading.invocation.storage;
    const Action action = reading.invocation.action;
    const bool writes_code =
        action == Action::Object || action == Action::Assembly;
    const std::string_view base = stem(file_name(source.path));

    source.outputs = reading.depfile;
    source.outputs.depfile_targets =
        storage.array_copy<std::string_view>(reading.depfile_targets);
    if (action != Action::Link && reading.output)
        source.outputs.main = *reading.output;
    else if (writes_code)
        source.outputs.main = join(storage, base, output_extension(action));

    if (!reading.depfile_wanted) {
        if (!reading.dependencies_only)
            source.outputs.depfile = {};
        return;
    }
    if (source.outputs.depfile.empty()) {
        /* beside the output that -o names, or by the source's name */
        const bool by_output = reading.output && sources == 1;
        source.outputs.depfile =
            join(storage, by_output ? stem(*reading.output) : base, ".d");
    }
    if (source.outputs.depfile_targets.empty()) {
        const std::string_view target = reading.output && action != Action::Link
                                            ? *reading.output
                                            : join(storage, base, ".o");
        source.outputs.depfile_targets =
            storage.array_copy<std::string_view>({&target, &target + 1});
    }
}

/* the options of the source's language; false: a -std that is not for it */
static void language_finish(Reading &reading, SourceInput &source)
{
    std::string_view wrong, language;
    if (auto *c = std::get_if<vroom::COptions>(&source.language)) {
        *c = reading.c;
        if (reading.c_standard.empty()) {
            wrong = reading.cxx_standard;
            language = "C";
        }
    } else if (auto *cxx = std::get_if<vroom::CxxOptions>(&source.language)) {
        *cxx = reading.cxx;
        if (reading.cxx_standard.empty()) {
            wrong = reading.c_standard;
            language = "C++";
        }
    }
    if (!wrong.empty())
        reading.report(Severity::Error, "err_drv_argument_not_allowed_with",
                       {"invalid argument '", wrong, "' not allowed with '",
                        language, "'"});
}

static void sources_finish(Reading &reading)
{
    uint32_t sources = 0;
    for (const vroom::Input &input : reading.invocation.inputs)
        sources += std::holds_alternative<SourceInput>(input);
    if (sources > 1 && reading.output &&
        reading.invocation.action != Action::Link)
        reading.report(Severity::Error,
                       "err_drv_output_argument_with_multiple_files",
                       {"cannot specify -o when generating multiple output "
                        "files"});
    for (vroom::Input &input : reading.invocation.inputs) {
        if (auto *source = std::get_if<SourceInput>(&input)) {
            language_finish(reading, *source);
            outputs_name(reading, *source, sources);
        }
    }
}

static void link_finish(Reading &reading)
{
    const vroom::Target &target = reading.toolchain.target;
    vroom::Storage &storage = reading.invocation.storage;
    vroom::LinkOptions &link = reading.link;

    link.output = reading.output.value_or("a.out");
    link.library_directories =
        storage.array_copy<std::string_view>(reading.library_directories);
    link.run_directories =
        storage.array_copy<std::string_view>(reading.run_directories);
    link.kind = reading.link_kind.value_or(
        target.system == vroom::System::Linux
            ? vroom::LinkOutput::PositionIndependentExecutable
            : vroom::LinkOutput::Executable);
    const bool has_elf = target.system == vroom::System::Linux ||
                         target.system == vroom::System::None;
    const vroom::ElfLinkOptions &elf = reading.elf;
    if (!has_elf && (!elf.soname.empty() || !elf.version_script.empty() ||
                     !elf.linker_script.empty() || elf.build_id))
        reading.report(Severity::Error, "err_drv_unsupported_opt_for_target",
                       {"unsupported linker option for this target: it is for "
                        "ELF files"});
    switch (target.system) {
    case vroom::System::Linux:
    case vroom::System::None:
        link.format = reading.elf;
        break;
    case vroom::System::Darwin:
        link.format = vroom::MachLinkOptions{};
        break;
    case vroom::System::Windows:
        link.format = vroom::PeLinkOptions{};
        break;
    case vroom::System::Wasi:
    case vroom::System::Emscripten:
        link.format = vroom::WasmLinkOptions{};
        break;
    }
    reading.invocation.link = link;
}

static void finish(Reading &reading, const CommandLine &line,
                   const Given &given)
{
    vroom::Invocation &invocation = reading.invocation;
    vroom::Storage &storage = invocation.storage;

    const std::string_view triple =
        reading.triple.empty() ? line.default_target : reading.triple;
    if (!target_triple_parse(triple, reading.toolchain.target))
        reading.report(Severity::Error, "err_target_unknown_triple",
                       {"unknown target triple '", triple, "'"});

    if (!reading.dependencies_only && !reading.depfile_wanted)
        for (const OptionId id : {options.id("MT"), options.id("MP")})
            if (given.has(id))
                reading.report(
                    Severity::Warning, "warn_drv_unused_argument",
                    {"argument unused during compilation: '", options.prefix(),
                     options.all()[static_cast<size_t>(id)].name, "'"});

    invocation.action =
        reading.dependencies_only ? Action::Dependencies : reading.action;
    invocation.directory = storage.text_copy(line.directory);
    invocation.preprocessor = reading.preprocessor;
    invocation.preprocessor.actions =
        storage.array_copy<vroom::MacroAction>(reading.macros);
    invocation.preprocessor.directories =
        storage.array_copy<vroom::IncludeDirectory>(reading.directories);
    invocation.codegen = reading.codegen;
    invocation.diagnostics = reading.diagnostics;
    invocation.diagnostics.warnings =
        storage.array_copy<vroom::WarningChoice>(reading.warnings);
    reading.toolchain.resource_directory =
        storage.text_copy(line.resource_directory);
    if (!reading.cxx_program)
        reading.toolchain.cxx_library = vroom::CxxLibrary::None;
    invocation.toolchain = reading.toolchain;

    if (invocation.inputs.empty())
        reading.report(Severity::Error, "err_drv_no_input_files",
                       {"no input files"});
    sources_finish(reading);
    link_finish(reading);
}

static void append(common::Buffer &text, std::string_view part)
{
    common::buffer_append(&text, part.data(), part.size());
}

template <size_t N>
static void help_table_print(const OptionTable<Reading, N> &table,
                             common::Buffer &text)
{
    constexpr size_t column = 30;
    for (const Option<Reading> &option : table.all()) {
        if (option.help.empty())
            continue;
        const size_t start = text.n;
        append(text, "  ");
        append(text, option.dashes == Dashes::One ? "" : "-");
        append(text, table.prefix());
        append(text, option.name);
        append(text, form_separator(option.form));
        append(text, option.value);
        while (text.n < start + column)
            append(text, " ");
        append(text, option.help);
        for (size_t i = 0; i < option.choices.count; i++) {
            append(text, i ? ", " : ": ");
            append(text, option.choices.names[i]);
        }
        append(text, "\n");
    }
}

void help_print(common::Buffer &text)
{
    help_table_print(options, text);
    help_table_print(features, text);
}

ParsedCommand parse(const CommandLine &line)
{
    ParsedCommand command;
    command.status = vroom::Status::Ok;
    vroom::Invocation &invocation = command.invocation.emplace();
    Reading reading = {.command = command, .invocation = invocation};

    /* the invocation's own copy: every value is a part of it */
    List<std::string_view> words;
    for (const std::string_view word : line.words)
        words.push_back(invocation.storage.text_copy(word));
    if (!words.empty())
        reading.cxx_program = file_name(words[0]).contains("++");

    Given given;
    words_read(reading, words, given);
    if (command.question) {
        command.invocation.reset();
    } else {
        environment_read(reading, line);
        finish(reading, line, given);
    }
    if (command.diagnostics.has_error()) {
        if (command.status == vroom::Status::Ok)
            command.status = vroom::Status::Failed;
        command.invocation.reset();
        command.question.reset();
    }
    return command;
}

void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       common::Buffer &text)
{
    /* (the message alone, until the style is written) */
    for (const vroom::Diagnostic &diagnostic : diagnostics.all()) {
        common::buffer_append(&text, diagnostic.message.data(),
                              diagnostic.message.size());
        common::buffer_append(&text, "\n", 1);
    }
}

} // namespace command::clang
