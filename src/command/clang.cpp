/*
 * clang.cpp: a clang or gcc command line to an invocation (command/clang.h).
 *
 * Two steps.  The words are read once, in order: an option by its row in
 * clang-options.h, anything else as an input.  Then finish() decides what
 * depends on more than one word: the target, each output's name, whether a
 * -std fits its source.
 */
#include "clang-developer.h"
#include "clang-features.h"
#include "clang-machine.h"
#include "clang-options.h"
#include "clang-reading.h"
#include "make-quote.h"
#include "rust-options.h"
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
    ValueName{".c", source_in(Language::C)},
    ValueName{".i", preprocessed_in(Language::C)},
    ValueName{".h", header_in(Language::C)},
    ValueName{".cc", source_in(Language::Cxx)},
    ValueName{".cp", source_in(Language::Cxx)},
    ValueName{".cpp", source_in(Language::Cxx)},
    ValueName{".cxx", source_in(Language::Cxx)},
    ValueName{".c++", source_in(Language::Cxx)},
    ValueName{".C", source_in(Language::Cxx)},
    ValueName{".CPP", source_in(Language::Cxx)},
    ValueName{".ii", preprocessed_in(Language::Cxx)},
    ValueName{".hh", header_in(Language::Cxx)},
    ValueName{".hpp", header_in(Language::Cxx)},
    ValueName{".hxx", header_in(Language::Cxx)},
    ValueName{".H", header_in(Language::Cxx)},
    ValueName{".rs", source_in(Language::Rust)},
    ValueName{".s", preprocessed_in(Language::Assembler)},
    ValueName{".S", source_in(Language::Assembler)},
    ValueName{".sx", source_in(Language::Assembler)}};

/* BySuffix: no source, so the linker's */
static InputLanguage language_of(const Reading &reading, std::string_view path)
{
    if (reading.language.language != Language::BySuffix)
        return reading.language;
    const std::string_view suffix = text_after(path, stem(path).size());
    const InputLanguage *known = value_find(suffixes, suffix);
    if (!known)
        return {};
    InputLanguage language = *known;
    if (language.language == Language::C && reading.cxx_program &&
        !language.is_preprocessed)
        language.language = Language::Cxx;
    return language;
}

/* the alternative alone: its options are known after the last word */
static vroom::LanguageOptions language_options(Language language)
{
    switch (language) {
    case Language::Cxx:
        return vroom::CxxOptions{};
    case Language::Rust:
        return vroom::RustOptions{};
    case Language::Assembler:
        return vroom::AssemblerOptions{};
    case Language::C:
    case Language::BySuffix:
        break;
    }
    return vroom::COptions{};
}

static void input_read(Reading &reading, std::string_view word)
{
    const InputLanguage language = language_of(reading, word);
    if (language.language != Language::BySuffix)
        reading.invocation.inputs.push_back(
            SourceInput{.path = word,
                        .is_header = language.is_header,
                        .is_preprocessed = language.is_preprocessed,
                        .language = language_options(language.language)});
    else if (word == "-")
        reading.report(Severity::Error, "err_drv_unknown_stdin_type",
                       {"-E or -x required when input is from standard input"});
    else
        gnu_linker::word_read(reading.linker, word);
}

/* ---- the words ---- */

/* Options that hold other options are taken apart first, so that no row's
   function reads words: -Xclang W and -Xpreprocessor W are W, and -Wp,A,B is A
   and B, where -MD's value is a file, as the preprocessor has it */
static void words_expand(common::VspanRange<const std::string_view> words,
                         List<std::string_view> &expanded)
{
    for (size_t i = 0; i < words.size(); i++) {
        const std::string_view word = words[i];
        const bool holds_next = word == "-Xclang" || word == "-Xpreprocessor";
        if (i && holds_next && i + 1 < words.size()) {
            expanded.push_back(words[++i]);
            continue;
        }
        if (!i || !word.starts_with("-Wp,")) {
            expanded.push_back(word);
            continue;
        }
        std::string_view rest = text_after(word, 4);
        while (!rest.empty()) {
            const std::string_view one = text_cut(rest, ',');
            expanded.push_back(one);
            if ((one == "-MD" || one == "-MMD") && !rest.empty()) {
                expanded.push_back("-MF");
                expanded.push_back(text_cut(rest, ','));
            }
        }
    }
}

/* a -f word is looked for among the features alone, and a -m word among the
   machine's */
static_assert(!options.has_any(features.prefix()));
static_assert(!options.has_any(machine.prefix()));

/* which of `options` the command has */
using Given = OptionSet<options.all().size()>;

static void optimization_ignore(Reading &reading, const Argument &argument)
{
    reading.ignored_optimizations.push_back(argument.word);
}

static consteval std::array<Option<Reading>, gcc_optimizations.size()>
ignored_rows()
{
    std::array<Option<Reading>, gcc_optimizations.size()> rows;
    for (size_t i = 0; i < rows.size(); i++)
        rows[i] =
            Row::equals_or_alone(gcc_optimizations[i], optimization_ignore)
                .or_off();
    return rows;
}
static constexpr OptionTable ignored_features("-f", ignored_rows());

/* the row that `word` is written by, of whatever table */
static OptionMatch<Reading> option_match(std::string_view word, Given &given)
{
    if (word.starts_with(features.prefix())) {
        const OptionMatch<Reading> feature = features.match(word);
        if (feature.option)
            return feature;
        const OptionMatch<Reading> ignored = ignored_features.match(word);
        return ignored.option ? ignored : developer_features.match(word);
    }
    if (word.starts_with(machine.prefix()))
        return machine.match(word);
    const OptionMatch<Reading> match = options.match(word);
    if (match.option) {
        given.add(match.id);
        return match;
    }
    const OptionMatch<Reading> rust = rust_options.match(word);
    return rust.option ? rust : developer_options.match(word);
}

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
        OptionMatch<Reading> match = option_match(word, given);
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
        const bool ends_empty = rest.ends_with(':');
        while (!rest.empty()) {
            const std::string_view part = text_cut(rest, ':');
            reading.directories.push_back({.kind = vroom::IncludeKind::User,
                                           .path = part.empty() ? "." : part});
        }
        if (ends_empty)
            reading.directories.push_back(
                {.kind = vroom::IncludeKind::User, .path = "."});
    }
}

/* ---- after the last word ---- */

static std::string_view output_extension(Action action)
{
    return action == Action::Assembly ? ".s" : ".o";
}

/* Its compile ends in a file of its own, that no link takes */
static bool is_precompiled(const SourceInput &source, Action action)
{
    return source.is_header && action >= Action::Assembly;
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
    const bool precompiles = is_precompiled(source, action);
    if ((action != Action::Link || precompiles) && reading.output)
        source.outputs.main = *reading.output;
    else if (precompiles)
        source.outputs.main =
            storage.text_join({file_name(source.path), ".pch"});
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
        const std::string_view target = make_quote(
            storage, reading.output && (action != Action::Link || precompiles)
                         ? *reading.output
                         : storage.text_join({base, ".o"}));
        source.outputs.depfile_targets =
            storage.array_copy<std::string_view>({&target, &target + 1});
    }
}

/* the options of the source's language, and that a -std is for it */
static void language_finish(Reading &reading, SourceInput &source)
{
    std::string_view wrong, language;
    if (auto *c = std::get_if<vroom::COptions>(&source.language)) {
        *c = reading.c;
        c->family = reading.family;
        if (reading.c_standard.empty()) {
            wrong = reading.cxx_standard;
            language = "C";
        }
    } else if (auto *cxx = std::get_if<vroom::CxxOptions>(&source.language)) {
        *cxx = reading.cxx;
        cxx->family = reading.family;
        if (reading.cxx_standard.empty()) {
            wrong = reading.c_standard;
            language = "C++";
        }
    } else if (auto *rust = std::get_if<vroom::RustOptions>(&source.language)) {
        *rust = reading.rust;
    } else {
        source.language = reading.assembler;
    }
    if (!wrong.empty())
        reading.report(Severity::Error, "err_drv_argument_not_allowed_with",
                       {"invalid argument '", wrong, "' not allowed with '",
                        language, "'"});
}

/* the lists of `rust`, which every Rust source of the command shares */
static void rust_finish(Reading &reading)
{
    vroom::Storage &storage = reading.invocation.storage;
    vroom::RustOptions &rust = reading.rust;
    rust.conditions =
        storage.array_copy<std::string_view>(reading.rust_conditions);
    rust.attributes =
        storage.array_copy<std::string_view>(reading.rust_attributes);
    rust.externals =
        storage.array_copy<vroom::RustExternal>(reading.rust_externals);
    rust.lints = storage.array_copy<vroom::RustLint>(reading.rust_lints);
}

static void sources_finish(Reading &reading)
{
    const Action action = reading.invocation.action;
    uint32_t sources = 0;
    bool writes_each = action != Action::Link; /* a file for each source */
    for (vroom::Input &input : reading.invocation.inputs) {
        if (auto *source = std::get_if<SourceInput>(&input)) {
            source->is_header = source->is_header || reading.precompiles;
            writes_each = writes_each || is_precompiled(*source, action);
            sources++;
        }
    }
    if (sources > 1 && reading.output && writes_each)
        reading.report(Severity::Error,
                       "err_drv_output_argument_with_multiple_files",
                       {"cannot specify -o when generating multiple output "
                        "files"});
    rust_finish(reading);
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
    if (reading.link_static_pie)
        linker.kind = vroom::LinkOutput::StaticPositionIndependentExecutable;
    else if (reading.link_static)
        linker.kind = vroom::LinkOutput::StaticExecutable;
    else if (!linker.kind && target.system == vroom::System::Linux)
        linker.kind = vroom::LinkOutput::PositionIndependentExecutable;
    gnu_linker::finish(linker, target);
}

/* What the command says of `group`, by its last word on it: whether its
   warnings are on, and are errors */
struct WarningChoiceResult {
    bool on = true;
    bool is_error = false;
};
static WarningChoiceResult warning_find(const Reading &reading,
                                        std::string_view group)
{
    using vroom::WarningState;
    bool on = true, all_are_errors = false;
    std::optional<bool> is_error;
    for (const vroom::WarningChoice &choice : reading.warnings) {
        const bool is_all = choice.group.empty();
        if (!is_all && choice.group != group)
            continue;
        const bool raises = choice.state == WarningState::Error;
        if (is_all) {
            all_are_errors = raises;
            continue;
        }
        if (raises || choice.state == WarningState::NotError)
            is_error = raises;
        if (choice.state != WarningState::NotError)
            on = choice.state != WarningState::Off;
    }
    return {.on = on, .is_error = is_error.value_or(all_are_errors)};
}

/* a warning about the command line; after the last word, since any of them may
   turn it off */
static void warn(Reading &reading, std::string_view group, std::string_view id,
                 std::initializer_list<std::string_view> parts)
{
    const WarningChoiceResult choice = warning_find(reading, group);
    if (!choice.on || reading.diagnostics.warnings_off)
        return;
    vroom::Storage text;
    reading.command.diagnostics.add(
        {.severity = choice.is_error ? Severity::Error : Severity::Warning,
         .id = id,
         .message = text.text_join(parts),
         .group = group,
         .raised_to_error = choice.is_error});
}

static constexpr std::string_view unused_group = "unused-command-line-argument";

static void ignored_options_warn(Reading &reading)
{
    for (const std::string_view word : reading.ignored_optimizations)
        warn(reading, "ignored-optimization-argument",
             "warn_drv_optimization_flag_not_supported",
             {"optimization flag '", word, "' is not supported"});
    if (reading.unused_quiet)
        return;
    for (const std::string_view word : reading.unused_words)
        warn(reading, unused_group, "warn_drv_unused_argument",
             {"argument unused during compilation: '", word, "'"});
}

static void unused_options_warn(Reading &reading, const Given &given)
{
    if (reading.unused_quiet || reading.dependencies_only ||
        reading.depfile_wanted)
        return;
    for (const OptionId id :
         {options.id("MT"), options.id("MQ"), options.id("MP")})
        if (given.has(id))
            warn(reading, unused_group, "warn_drv_unused_argument",
                 {"argument unused during compilation: '", options.prefix(),
                  options.all()[static_cast<size_t>(id)].name, "'"});
}

static void unimplemented_warn_one(Reading &reading,
                                   std::initializer_list<std::string_view> word,
                                   std::string_view effect)
{
    vroom::Storage text;
    warn(reading, unused_group, "warn_not_implemented",
         {text.text_join(word), " is not implemented yet: ", effect});
}

static bool has_c_source(const Reading &reading)
{
    for (const vroom::Input &input : reading.invocation.inputs)
        if (const auto *source = std::get_if<SourceInput>(&input))
            if (std::holds_alternative<vroom::COptions>(source->language))
                return true;
    return false;
}

static void unimplemented_warn(Reading &reading)
{
    if (reading.unused_quiet || reading.invocation.action == Action::Check)
        return;
    const vroom::CodegenSettings &settings = reading.settings;
    const bool checks_bounds = settings.array_bounds_checked &&
                               settings.failed_check_traps &&
                               !has_c_source(reading);
    UnimplementedOptions &asked = reading.unimplemented;
    if (!has_c_source(reading)) /* tentative definitions are C's */
        asked.words[static_cast<size_t>(Unimplemented::CommonSymbols)] = {};
    for (size_t i = 0; i < unimplemented_count; i++)
        if (!asked.words[i].empty())
            unimplemented_warn_one(reading, {asked.words[i]},
                                   unimplemented_effects[i]);
    /* (the first name is "undefined", which array-bounds is a part of) */
    for (size_t i = 0; i < sanitizer_names.size(); i++)
        if (asked.sanitizers[i])
            unimplemented_warn_one(reading, {"-fsanitize=", sanitizer_names[i]},
                                   !i && checks_bounds
                                       ? "only array bounds are checked"
                                       : "nothing is checked");
    /* (made in C++ alone, and only as traps) */
    std::string_view missing;
    if (!settings.failed_check_traps)
        missing = "without -fsanitize-trap=array-bounds nothing is checked";
    else if (has_c_source(reading))
        missing = "in C nothing is checked";
    if (settings.array_bounds_checked && !asked.sanitizers[0] &&
        !missing.empty())
        unimplemented_warn_one(reading, {"-fsanitize=array-bounds"}, missing);
}

static bool has_code_model(vroom::Architecture architecture,
                           vroom::CodeModel model)
{
    if (model == vroom::CodeModel::Small)
        return true;
    if (architecture == vroom::Architecture::X64)
        return model != vroom::CodeModel::Tiny;
    return architecture == vroom::Architecture::A64 &&
           (model == vroom::CodeModel::Tiny ||
            model == vroom::CodeModel::Large);
}

/* what only one processor has, asked of another */
static void machine_check(Reading &reading, std::string_view triple)
{
    const vroom::Architecture architecture =
        reading.toolchain.target.architecture;
    const bool is_x64 = architecture == vroom::Architecture::X64;
    const bool is_a64 = architecture == vroom::Architecture::A64;
    std::string_view &branches =
        reading.unimplemented
            .words[static_cast<size_t>(Unimplemented::BranchProtectionA64)];
    std::string_view wrong;
    if (!is_x64 && !reading.x86_word.empty())
        wrong = reading.x86_word;
    else if (!is_x64 && reading.branches.call_thunks)
        wrong = "-mretpoline-external-thunk";
    else if (!is_a64 && reading.settings.strict_alignment)
        wrong = "-mstrict-align";
    else if (!is_a64 && !branches.empty()) {
        wrong = "-mbranch-protection=";
        branches = {}; /* (no warning as well) */
    }
    if (!wrong.empty())
        reading.report(
            Severity::Error, "err_drv_unsupported_opt_for_target",
            {"unsupported option '", wrong, "' for target '", triple, "'"});
    for (const auto &model : code_models)
        if (model.value == reading.settings.code_model &&
            !has_code_model(architecture, model.value))
            reading.report(Severity::Error,
                           "err_drv_unsupported_option_argument_for_target",
                           {"unsupported argument '", model.name,
                            "' to option '-mcmodel=' for target '", triple,
                            "'"});
    /* (the entry's room is made on x86-64) */
    if (is_a64 && reading.settings.patchable_entry.count)
        reading.unimplemented
            .words[static_cast<size_t>(Unimplemented::PatchableEntryA64)] =
            "-fpatchable-function-entry";
}

/* the parts of the request that the options wrote one by one */
static vroom::CodegenRequest codegen_finish(Reading &reading)
{
    vroom::Storage &storage = reading.invocation.storage;
    vroom::CodegenRequest codegen = reading.codegen;
    codegen.settings = reading.settings;
    codegen.settings.floating = reading.floating;
    codegen.settings.debug = reading.debug;
    codegen.settings.stack_guard = reading.stack_guard;
    codegen.settings.branches = reading.branches;
    codegen.settings.builtins_disabled =
        storage.array_copy<std::string_view>(reading.builtins_disabled);
    return codegen;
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

    machine_check(reading, triple);
    reading.toolchain.target.features =
        storage.array_copy<std::string_view>(reading.cpu_features);

    invocation.action =
        reading.dependencies_only ? Action::Dependencies : reading.action;
    invocation.preprocessor = reading.preprocessor;
    invocation.preprocessor.actions =
        storage.array_copy<vroom::MacroAction>(reading.macros);
    invocation.preprocessor.directories =
        storage.array_copy<vroom::IncludeDirectory>(reading.directories);
    invocation.preprocessor.embed_directories =
        storage.array_copy<std::string_view>(reading.embed_directories);
    invocation.preprocessor.shown_prefixes =
        storage.array_copy<vroom::PathPrefix>(reading.shown_prefixes);
    invocation.preprocessor.precompiled = reading.precompiled;
    invocation.codegen = codegen_finish(reading);
    invocation.inspection = reading.inspection;
    invocation.inspection.tokens = reading.tokens;
    invocation.inspection.cxx = reading.cxx_inspection;
    invocation.inspection.vir = reading.vir;
    invocation.diagnostics = reading.diagnostics;
    invocation.diagnostics.warnings =
        storage.array_copy<vroom::WarningChoice>(reading.warnings);
    if (reading.toolchain.resource_directory.empty())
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
    ignored_options_warn(reading);
    unused_options_warn(reading, given);
    unimplemented_warn(reading);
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

void help_print(common::Buffer &text, bool with_developer_options)
{
    help_table_print(options, text);
    help_table_print(features, text);
    help_table_print(machine, text);
    help_table_print(rust_options, text);
    if (with_developer_options) {
        help_table_print(developer_features, text);
        help_table_print(developer_options, text);
    }
}

ParsedCommand parse(const CommandLine &line)
{
    ParsedCommand command;
    List<std::string_view> given_words, words;
    command_begin(command, line, given_words);
    words_expand(given_words, words);
    Reading reading(command);
    if (!words.empty())
        reading.cxx_program = file_name(words[0]).contains("++");
    Given given;
    words_read(reading, words, given);
    /* -Wl,--version, and nothing to link */
    if (command.invocation->inputs.empty() && reading.linker.asked)
        command.question = *reading.linker.asked == Question::Help
                               ? Question::LinkerHelp
                               : Question::LinkerVersion;
    command.presentation = reading.presentation;
    command.presentation.sarif_path =
        command.storage.text_copy(reading.presentation.sarif_path);
    command.presentation.html_path =
        command.storage.text_copy(reading.presentation.html_path);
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
