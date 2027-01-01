/*
 * rustc.cpp: rustc's command line (command/rustc.h).
 *
 *   words -> rows of rustc-options.h -> Reading -> finish -> Command
 */
#include "command/rustc.h"

#include "rustc-options.h"
#include "target-triple.h"
#include <optional>

namespace command::rustc
{

using vroom::Severity;

/* ---- the words ---- */

/* "-C" and what is behind it, with "-" for each "_" of its name */
static std::string_view word_join(std::string_view prefix,
                                  std::string_view word,
                                  vroom::Storage &storage)
{
    std::string_view value = word;
    List<char> name;
    name.append_range(prefix);
    name.append_range(text_cut(value, '='));
    for (char &c : name)
        if (c == '_')
            c = '-';
    value = text_after(word, name.size() - prefix.size());
    return storage.text_join({{name.data(), name.size()}, value});
}

template <size_t N>
static void group_read(Reading &reading, const OptionTable<Reading, N> &table,
                       std::string_view word)
{
    word = word_join(table.prefix(), word, reading.invocation.storage);
    const OptionMatch<Reading> match = table.match(word);
    if (!match.option)
        reading.unknown_refuse(word);
    else if (match.value != ValuePlace::InWord)
        reading.value_missing(word);
    else if (match.option->apply)
        match.option->apply(reading, match.argument);
}

static void input_read(Reading &reading, std::string_view word)
{
    if (!reading.source.empty())
        reading.report(Severity::Error, "multiple-inputs",
                       {"multiple input filenames provided (first two "
                        "filenames are `",
                        reading.source, "` and `", word, "`)"});
    reading.source = word;
}

/* -C WORD, -CWORD, --codegen WORD or --codegen=WORD: its WORD; `at` goes on when
   that is the next word.  False: the word is no such option */
static bool group_take(std::string_view letter, std::string_view name,
                       common::VspanRange<const std::string_view> words,
                       size_t &at, std::string_view &value)
{
    const std::string_view word = words[at];
    if (word == letter || (!name.empty() && word == name)) {
        value = {};
        if (at + 1 < words.size())
            value = words[++at];
        return true;
    }
    if (word.starts_with(letter)) {
        value = text_after(word, letter.size());
        return true;
    }
    if (name.empty() || !word.starts_with(name) || word[name.size()] != '=')
        return false;
    value = text_after(word, name.size() + 1);
    return true;
}

static void words_read(Reading &reading,
                       common::VspanRange<const std::string_view> words)
{
    for (size_t i = 1; i < words.size(); i++) {
        const std::string_view word = words[i];
        if (word == "-" || !word.starts_with('-')) {
            input_read(reading, word);
            continue;
        }
        std::string_view value;
        if (group_take("-C", "--codegen", words, i, value)) {
            group_read(reading, codegen_options, value);
            continue;
        }
        if (group_take("-Z", {}, words, i, value)) {
            group_read(reading, unstable_options, value);
            continue;
        }
        OptionMatch<Reading> match = options.match(word);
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

/* ---- after the last word ---- */

static std::string_view file_stem(std::string_view path)
{
    if (const size_t slash = path.find_last_of("/\\"); slash != path.npos)
        path = text_after(path, slash + 1);
    return text_first(path, path.rfind('.'));
}

/* a name of Rust's from a file's */
static std::string_view name_of(std::string_view text, vroom::Storage &storage)
{
    List<char> name;
    name.append_range(text);
    for (char &c : name)
        if (c == '-' || c == '.')
            c = '_';
    return storage.text_copy({name.data(), name.size()});
}

static void crate_finish(Reading &reading)
{
    vroom::Storage &storage = reading.invocation.storage;
    Crate &crate = reading.rustc.crate;
    if (crate.name.empty() && reading.source == "-")
        crate.name = "rust_out";
    else if (crate.name.empty())
        crate.name = name_of(file_stem(reading.source), storage);
    std::string_view apart = reading.extra_name;
    if (apart.empty() && !reading.metadata_hash.empty())
        apart = storage.text_join({"_", reading.metadata_hash});
    crate.id = name_of(storage.text_join({crate.name, apart}), storage);
    if (!reading.incremental.empty())
        reading.rust.crates_image =
            storage.text_join({reading.incremental, "/", crate.id, ".crates"});
    crate.source = reading.source;
    crate.directory = reading.invocation.directory;
    crate.edition = reading.rust.edition;
    crate.debug_assertions = reading.rust.debug_assertions.value_or(
        reading.settings().level == vroom::OptimizationLevel::O0);
    crate.overflow_checks =
        reading.rust.overflow_checks.value_or(crate.debug_assertions);
    crate.conditions = storage.array_copy<std::string_view>(reading.conditions);
    crate.remaps = storage.array_copy<vroom::RustRemap>(reading.remaps);
    crate.uses = storage.array_copy<CrateUse>(reading.uses);
    crate.link_words = storage.array_copy<std::string_view>(reading.link_words);
}

static bool makes_program(const Reading &reading)
{
    const auto &types = reading.rustc.types;
    return reading.rust.tests || types.empty() ||
           types[0] == CrateType::Program;
}

/* the names of what --emit asks for */
static void outputs_finish(Reading &reading)
{
    vroom::Storage &storage = reading.invocation.storage;
    Outputs &outputs = reading.rustc.outputs;
    std::string_view directory = reading.output_directory;
    if (!directory.empty())
        directory = storage.text_join({directory, "/"});
    const std::string_view base =
        storage.text_join({reading.rustc.crate.name, reading.extra_name});
    if (!reading.emits)
        reading.program.is_on = true;
    /* (-o is one file's name; of several it is the program's, as rustc) */
    if (reading.program.path.empty())
        reading.program.path = reading.output;
    else if (reading.metadata.path.empty() && !reading.program.is_on)
        reading.metadata.path = reading.output;
    const bool is_windows = reading.target().system == vroom::System::Windows;
    if (reading.program.is_on) {
        std::string_view path = reading.program.path;
        const bool is_program = makes_program(reading);
        const bool is_macros =
            !is_program &&
            reading.rust.crate == vroom::RustCrate::ProceduralMacros;
        std::string_view before = "lib", after = ".rlib";
        if (is_program)
            before = after = "";
        else if (is_macros)
            after = ".so";
        if (is_program && is_windows)
            after = ".exe";
        if (is_macros && reading.target().system == vroom::System::Darwin)
            after = ".dylib";
        if (is_macros && is_windows) {
            before = "";
            after = ".dll";
        }
        if (path.empty())
            path = storage.text_join({directory, before, base, after});
        if (is_program || is_macros)
            outputs.program = path;
        else
            outputs.library = path;
    }
    if (reading.metadata.is_on) {
        outputs.metadata = reading.metadata.path;
        if (outputs.metadata.empty())
            outputs.metadata =
                storage.text_join({directory, "lib", base, ".rmeta"});
    }
    if (reading.dependencies.is_on) {
        outputs.dependencies = reading.dependencies.path;
        if (outputs.dependencies.empty())
            outputs.dependencies = storage.text_join({directory, base, ".d"});
    }
}

/* what the crate is made as: a library for other languages is not made, which is
   no reason to refuse its rlib, nor to check it */
static void type_finish(Reading &reading)
{
    using vroom::RustCrate;
    std::optional<CrateType> made;
    bool is_foreign = false;
    for (const CrateType type : reading.rustc.types) {
        if (type == CrateType::DynamicLibrary ||
            type == CrateType::StaticLibrary)
            is_foreign = true;
        else if (made.value_or(type) != type)
            reading.report(Severity::Error, "crate-type",
                           {"one crate type at a time is supported"});
        else
            made = type;
    }
    const bool is_linked = !reading.emits || reading.program.is_on;
    if (is_foreign && is_linked && made)
        reading.report(Severity::Warning, "crate-type",
                       {"libraries for other languages are not supported yet: "
                        "only the crate's other type is made"});
    else if (is_foreign && is_linked)
        reading.report(Severity::Error, "crate-type",
                       {"libraries for other languages are not supported yet: "
                        "--crate-type=dylib, cdylib and staticlib"});
    if (is_foreign && !made)
        made = CrateType::Library;
    reading.rust.crate = RustCrate::Program;
    if (made == CrateType::Library)
        reading.rust.crate = RustCrate::Library;
    else if (made == CrateType::ProceduralMacros)
        reading.rust.crate = RustCrate::ProceduralMacros;
}

/* cargo says where it is: beside the rustc whose library a project is for */
static std::string_view cargo_sysroot(const CommandLine &line)
{
    static constexpr std::string_view place = "/bin/cargo";
    for (const EnvironmentVariable &variable : line.environment)
        if (variable.name == "CARGO" && variable.value.ends_with(place))
            return text_first(variable.value,
                              variable.value.size() - place.size());
    return {};
}

static void finish(Reading &reading, const CommandLine &line)
{
    vroom::Invocation &invocation = reading.invocation;
    vroom::Storage &storage = invocation.storage;
    Command &rustc = reading.rustc;
    invocation.toolchain.resource_directory =
        storage.text_copy(line.resource_directory);
    rustc.host = storage.text_copy(line.default_target);
    std::string_view triple = reading.triple;
    if (triple.empty())
        triple = rustc.host;
    if (!target_triple_parse(triple, reading.target()))
        reading.report(
            Severity::Error, "target",
            {"could not find specification for target \"", triple, "\""});
    reading.target().triple = triple;
    reading.target().features =
        storage.array_copy<std::string_view>(reading.features);
    rustc.parsed.triple = triple;
    if (reading.verbose)
        for (Question &question : rustc.questions)
            if (question == Question::Version)
                question = Question::VerboseVersion;
    if (reading.leaves_library_out)
        reading.sysroot = {};
    else if (reading.sysroot.empty())
        reading.sysroot = storage.text_copy(cargo_sysroot(line));

    vroom::RustOptions &rust = reading.rust;
    rust.sysroot = reading.sysroot;
    rustc.library = {.is_left_out = reading.leaves_library_out,
                     .sysroot = rust.sysroot,
                     .image = rust.library_image,
                     .object = rust.library_object};
    rust.conditions = storage.array_copy<std::string_view>(reading.conditions);
    rust.attributes = storage.array_copy<std::string_view>(reading.attributes);
    rust.lints = storage.array_copy<vroom::RustLint>(reading.lints);
    rust.remaps = storage.array_copy<vroom::RustRemap>(reading.remaps);

    if (reading.source.empty() && rustc.questions.empty())
        reading.report(Severity::Error, "no-input",
                       {"no input filename given"});
    if (rustc.questions.empty())
        type_finish(reading);
    crate_finish(reading);
    outputs_finish(reading);
    if (!reading.unwritten.empty())
        reading.report(Severity::Warning, "emit",
                       {"--emit=", reading.unwritten,
                        " is not supported: the crate is checked and that file "
                        "is not written"});

    using vroom::Action;
    if (rust.part == vroom::RustPart::StandardLibrary) {
        invocation.action = Action::Object;
    } else if (!rustc.outputs.program.empty()) {
        invocation.action = Action::Link;
        rustc.link_arguments =
            storage.array_copy<std::string_view>(reading.link_arguments);
        rustc.links_statically = reading.links_statically;
    } else {
        /* (what it uses of other crates was checked with those) */
        invocation.action = Action::Check;
        rust.part = vroom::RustPart::OneCrate;
        if (rustc.makes_object())
            invocation.action = Action::Object;
    }
    invocation.inputs.push_back(vroom::SourceInput{
        .path = reading.source, .language = rust, .outputs = {}});
    if (rust.part == vroom::RustPart::StandardLibrary)
        std::get_if<vroom::SourceInput>(&invocation.inputs[0])->outputs.main =
            reading.output;
}

Command parse(const CommandLine &line)
{
    Command command;
    List<std::string_view> words;
    command_begin(command.parsed, line, words);
    Reading reading(command);
    reading.rust.edition = vroom::RustEdition::Rust2015;
    words_read(reading, words);
    finish(reading, line);
    if (command.parsed.diagnostics.has_error())
        command.parsed.status = vroom::Status::Failed;
    return command;
}

} // namespace command::rustc
