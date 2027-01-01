/*
 * clang-sources.cpp: the inputs of a clang command: which language each is in, and
 * the names of the files that its compile writes (clang-reading.h).
 */
#include "clang-reading.h"
#include "command/make-quote.h"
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
    ValueName{".cppm", module_unit},
    ValueName{".ccm", module_unit},
    ValueName{".cxxm", module_unit},
    ValueName{".c++m", module_unit},
    ValueName{".ixx", module_unit},
    ValueName{".iim", module_unit_preprocessed},
    ValueName{".pcm",
              InputLanguage{.language = Language::Cxx, .is_module_file = true}},
    ValueName{".hh", header_in(Language::Cxx)},
    ValueName{".hpp", header_in(Language::Cxx)},
    ValueName{".hxx", header_in(Language::Cxx)},
    ValueName{".H", header_in(Language::Cxx)},
    ValueName{".mm", objective_cxx},
    ValueName{".mii", objective_cxx_preprocessed},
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
static vroom::LanguageOptions language_options(const InputLanguage &language)
{
    switch (language.language) {
    case Language::Cxx:
        return vroom::CxxOptions{.objective = language.is_objective};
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

void objective_c_refuse(Reading &reading)
{
    reading.report(Severity::Error, "err_not_implemented",
                   {"Objective-C is not supported"});
}

void input_read(Reading &reading, std::string_view word)
{
    reading.language_word = {};
    if (reading.language.language == Language::BySuffix &&
        (word.ends_with(".m") || word.ends_with(".mi")))
        objective_c_refuse(reading);
    const InputLanguage language = language_of(reading, word);
    if (language.language != Language::BySuffix)
        reading.invocation.inputs.push_back(
            SourceInput{.path = word,
                        .is_header = language.is_header,
                        .is_preprocessed = language.is_preprocessed,
                        .is_module_unit = language.is_module_unit,
                        .is_module_file = language.is_module_file,
                        .language = language_options(language)});
    else if (word == "-") {
        /* (C, also for clang++; whether that will do sources_finish knows) */
        reading.input_unnamed = true;
        reading.invocation.inputs.push_back(
            SourceInput{.path = word, .language = vroom::COptions{}});
    } else
        gnu_linker::word_read(reading.linker, word);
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

/* [impl.clang]: --precompile writes it to -o; -fmodule-output to the name that
   it has, or beside the object, or without one beside the source */
static std::string_view module_file_name(const Reading &reading,
                                         const SourceInput &source,
                                         vroom::Storage &storage)
{
    if (!source.is_module_unit || source.is_module_file)
        return {};
    if (reading.only_module_file && reading.output)
        return *reading.output;
    if (!reading.only_module_file && !reading.module_output)
        return {};
    if (reading.module_output && !reading.module_output->empty())
        return *reading.module_output;
    std::string_view beside = source.path;
    if (!reading.only_module_file && reading.output)
        beside = *reading.output;
    return storage.text_join({stem(beside), ".pcm"});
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
    /* "-o -" is the program's output: the bytes come back in the result */
    const bool to_stream = reading.output && *reading.output == "-";
    const bool names_file = reading.output && !to_stream;

    source.outputs = reading.depfile;
    source.outputs.depfile_targets =
        storage.array_copy<std::string_view>(reading.depfile_targets);
    source.outputs.module_file = module_file_name(reading, source, storage);
    const bool precompiles = is_precompiled(source, action);
    const bool has_own = action != Action::Link || precompiles;
    /* a check writes nothing but a listing of the records' layouts */
    const bool writes_nothing =
        action == Action::Check &&
        (!reading.inspection().layouts_listed || sources > 1);
    if (writes_nothing || (has_own && to_stream))
        source.outputs.main = {};
    else if (has_own && names_file)
        source.outputs.main = *reading.output;
    else if (precompiles)
        source.outputs.main =
            storage.text_join({file_name(source.path), ".pch"});
    else if (writes_code)
        source.outputs.main =
            storage.text_join({base, output_extension(action)});

    if (!reading.depfile_wanted && !reading.dependencies_only) {
        source.outputs.depfile = {};
        return;
    }
    if (reading.depfile_wanted && source.outputs.depfile.empty()) {
        /* beside the output that -o names, or by the source's name */
        const bool by_output = names_file && sources == 1;
        source.outputs.depfile =
            storage.text_join({by_output ? stem(*reading.output) : base, ".d"});
    }
    if (source.outputs.depfile_targets.empty()) {
        /* (-o is meant also when it names the program: make knows no object) */
        const bool is_output = names_file && reading.depfile_wanted;
        const std::string_view target =
            make_quote(storage, is_output ? *reading.output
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
        const bool is_objective = cxx->objective;
        *cxx = reading.cxx;
        cxx->objective = is_objective;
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
    bool has_rust = false;
    for (const vroom::Input &input : reading.invocation.inputs)
        if (const auto *source = std::get_if<SourceInput>(&input))
            has_rust = has_rust || std::holds_alternative<vroom::RustOptions>(
                                       source->language);
    if (!has_rust)
        for (const std::string_view word : reading.rust_words)
            reading.unknown_refuse(word);
    vroom::Storage &storage = reading.invocation.storage;
    vroom::RustOptions &rust = reading.rust;
    rust.conditions =
        storage.array_copy<std::string_view>(reading.rust_conditions);
    rust.attributes =
        storage.array_copy<std::string_view>(reading.rust_attributes);
    rust.externals =
        storage.array_copy<vroom::RustExternal>(reading.rust_externals);
    rust.lints = storage.array_copy<vroom::RustLint>(reading.rust_lints);
    rust.remaps = storage.array_copy<vroom::RustRemap>(reading.rust_remaps);
    /* (rustc's --sysroot has Rust's library, and none of the system's) */
    if (has_rust)
        rust.sysroot = std::exchange(reading.toolchain().sysroot, {});
}

void sources_finish(Reading &reading)
{
    const Action action = reading.invocation.action;
    reading.cxx.modules =
        reading.invocation.storage.array_copy<vroom::ModuleSource>(
            reading.modules);
    if (reading.input_unnamed && action != Action::Preprocess)
        reading.report(Severity::Error, "err_drv_unknown_stdin_type",
                       {"-E or -x required when input is from standard input"});
    uint32_t sources = 0, precompiled = 0, linked = 0;
    for (vroom::Input &input : reading.invocation.inputs) {
        if (auto *source = std::get_if<SourceInput>(&input)) {
            source->is_header = source->is_header || reading.precompiles;
            sources++;
            if (is_precompiled(*source, action))
                precompiled++;
            else
                linked++;
        } else {
            linked++;
        }
    }
    /* a link writes one file, of all that it takes */
    const uint32_t outputs =
        action == Action::Link ? precompiled + (linked ? 1 : 0) : sources;
    const bool writes = action != Action::Check || reading.only_module_file;
    if (writes && outputs > 1 && reading.output)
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

bool has_c_source(const Reading &reading)
{
    for (const vroom::Input &input : reading.invocation.inputs)
        if (const auto *source = std::get_if<SourceInput>(&input))
            if (std::holds_alternative<vroom::COptions>(source->language))
                return true;
    return false;
}

bool is_cxx_program(std::string_view path)
{
    return file_name(path).contains("++");
}

} // namespace command::clang
