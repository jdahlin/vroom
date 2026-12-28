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

/* ---- inputs ---- */

static std::string_view file_name(std::string_view path)
{
    const size_t slash = path.rfind('/');
    return slash == path.npos ? path : text_after(path, slash + 1);
}

/* the path without its extension */
static std::string_view stem(std::string_view path)
{
    const size_t dot = path.rfind('.');
    const size_t slash = path.rfind('/');
    const size_t name = slash == path.npos ? 0 : slash + 1;
    return dot == path.npos || dot <= name ? path : text_first(path, dot);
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
        gnu_linker::word_read(reading.linker, word);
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
            reading.unknown_refuse(word);
            continue;
        }
        if (match.value == ValuePlace::NextWord && i + 1 < words.size()) {
            match.argument.value = words[++i];
            match.argument.value_is_a_word = true;
        } else if (match.value != ValuePlace::InWord) {
            reading.value_missing(word);
            continue;
        }
        if (!is_feature)
            given.add(match.id);
        if (match.option->apply)
            match.option->apply(reading, match.argument);
    }
}

/* ---- the environment ---- */

static void environment_read(Reading &reading, const CommandLine &line)
{
    for (const EnvironmentVariable &variable : line.environment) {
        if (variable.name != "CPATH" || variable.value.empty())
            continue;
        /* as -I, behind the command's own; an empty part is "." */
        std::string_view rest =
            reading.invocation.storage.text_copy(variable.value);
        while (true) {
            const size_t colon = rest.find(':');
            const std::string_view part = text_first(rest, colon);
            reading.directories.push_back({.kind = vroom::IncludeKind::User,
                                           .path = part.empty() ? "." : part});
            if (colon == rest.npos)
                break;
            rest = text_after(rest, colon + 1);
        }
    }
}

/* ---- after the last word ---- */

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
        source.outputs.main =
            storage.text_join({base, output_extension(action)});

    if (!reading.depfile_wanted) {
        if (!reading.dependencies_only)
            source.outputs.depfile = {};
        return;
    }
    if (source.outputs.depfile.empty()) {
        /* beside the output that -o names, or by the source's name */
        const bool by_output = reading.output && sources == 1;
        source.outputs.depfile =
            storage.text_join({by_output ? stem(*reading.output) : base, ".d"});
    }
    if (source.outputs.depfile_targets.empty()) {
        const std::string_view target = reading.output && action != Action::Link
                                            ? *reading.output
                                            : storage.text_join({base, ".o"});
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
    gnu_linker::Reading &linker = reading.linker;
    const vroom::Target &target = reading.toolchain.target;
    /* what clang tells the linker, unless the command did */
    if (reading.output)
        linker.link.output = *reading.output;
    if (reading.link_static)
        linker.kind = vroom::LinkOutput::StaticExecutable;
    else if (!linker.kind && target.system == vroom::System::Linux)
        linker.kind = vroom::LinkOutput::PositionIndependentExecutable;
    gnu_linker::finish(linker, target);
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
    List<std::string_view> words;
    command_begin(command, line, words);
    Reading reading(command);
    if (!words.empty())
        reading.cxx_program = file_name(words[0]).contains("++");
    Given given;
    words_read(reading, words, given);
    if (!command.question) {
        environment_read(reading, line);
        finish(reading, line, given);
    }
    command_end(command);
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
