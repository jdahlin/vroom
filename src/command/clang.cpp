/*
 * clang.cpp: a clang or gcc command line to an invocation (command/clang.h).
 *
 * Two steps.  The words are read once, in order: an option by its row in
 * clang-options.h, anything else as an input.  Then finish() decides what
 * depends on more than one word: the target, each output's name, whether a
 * -std fits its source.
 */
#include <array>
#include <stdint.h>
#include <stdio.h>

#include "clang-developer.h"
#include "clang-features.h"
#include "clang-machine.h"
#include "clang-options.h"
#include "clang-reading.h"
#include "clang-unseen.h"
#include "rust-options.h"
#include "target-triple.h"
#include "text.h"

namespace command::clang
{

using vroom::Action;
using vroom::Severity;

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
        /* (without one it stays, and has a row that misses its value) */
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

/* a -f word has one table: no table hides another's row */
static_assert(!features.shares_with(ignored_features));
static_assert(!features.shares_with(developer_features));
static_assert(!ignored_features.shares_with(developer_features));
static_assert(!unseen_features.shares_with(features));
static_assert(!unseen_features.shares_with(ignored_features));
static_assert(!unseen_features.shares_with(developer_features));
static_assert(!options.shares_with(rust_options));
static_assert(!options.shares_with(developer_options));
static_assert(!rust_options.shares_with(developer_options));

/* the row that `word` is written by, of whatever table */
static OptionMatch<Reading> option_match(Reading &reading,
                                         std::string_view word, Given &given)
{
    if (word.starts_with(features.prefix())) {
        const OptionMatch<Reading> feature = features.match(word);
        if (feature.option)
            return feature;
        const OptionMatch<Reading> unseen = unseen_features.match(word);
        if (unseen.option)
            return unseen;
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
    if (rust.option)
        reading.rust_words.push_back(word);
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
            input_read(reading, word);
            continue;
        }
        if (word == "--") {
            only_inputs = true;
            continue;
        }
        OptionMatch<Reading> match = option_match(reading, word, given);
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

/* clang puts those of -iwithprefix before -idirafter's and those of
   -iwithprefixbefore behind -I's, whatever their order was */
static void prefixed_directories_add(Reading &reading)
{
    if (reading.prefixed_directories.empty())
        return;
    List<vroom::IncludeDirectory> all;
    for (const auto &directory : reading.prefixed_directories)
        if (directory.kind == vroom::IncludeKind::SystemLast)
            all.push_back(directory);
    all.append_range(reading.directories);
    for (const auto &directory : reading.prefixed_directories)
        if (directory.kind != vroom::IncludeKind::SystemLast)
            all.push_back(directory);
    reading.directories = std::move(all);
}

/* -iwithsysroot's, for which the last word on the sysroot counts.  Only cc1 of
   clang has the option: it comes through -Xclang, whose words clang puts
   behind its own, so these are behind -isystem's */
static void sysroot_directories_add(Reading &reading)
{
    const std::string_view sysroot = reading.toolchain().sysroot;
    for (const std::string_view path : reading.sysroot_directories)
        reading.directories.push_back(
            {.kind = vroom::IncludeKind::System,
             .path = path.starts_with('/')
                         ? reading.invocation.storage.text_join({sysroot, path})
                         : path});
}

/* ---- the environment ---- */

/* directories for #include, behind the command's own of the same kind */
struct IncludeVariable {
    std::string_view name;
    vroom::IncludeKind kind;
};
static constexpr auto include_variables = std::to_array<IncludeVariable>(
    {{.name = "CPATH", .kind = vroom::IncludeKind::User},
     {.name = "C_INCLUDE_PATH", .kind = vroom::IncludeKind::SystemPlainC},
     {.name = "CPLUS_INCLUDE_PATH", .kind = vroom::IncludeKind::SystemCxx}});

static void environment_read(Reading &reading, const CommandLine &line)
{
    for (const EnvironmentVariable &variable : line.environment) {
        const IncludeVariable *includes = nullptr;
        for (const IncludeVariable &known : include_variables)
            if (known.name == variable.name)
                includes = &known;
        if (!includes || variable.value.empty())
            continue;
        /* (an empty part is ".") */
        std::string_view rest =
            reading.invocation.storage.text_copy(variable.value);
        const bool ends_empty = rest.ends_with(':');
        while (!rest.empty()) {
            const std::string_view part = text_cut(rest, ':');
            reading.directories.push_back(
                {.kind = includes->kind, .path = part.empty() ? "." : part});
        }
        if (ends_empty)
            reading.directories.push_back(
                {.kind = includes->kind, .path = "."});
    }
}

/* ---- after the last word ---- */

static void link_finish(Reading &reading)
{
    gnu_linker::Reading &linker = reading.linker;
    const vroom::Target &target = reading.toolchain().target;
    /* what clang tells the linker, unless the command did */
    if (reading.output)
        linker.link().output = *reading.output;
    if (reading.link_static_pie)
        linker.kind = vroom::LinkOutput::StaticPositionIndependentExecutable;
    else if (reading.link_static)
        linker.kind = vroom::LinkOutput::StaticExecutable;
    else if (!linker.kind && target.system == vroom::System::Linux)
        linker.kind = vroom::LinkOutput::PositionIndependentExecutable;
    if (reading.runtime().threads)
        linker.wasm.shared_memory = true;
    gnu_linker::finish(linker, target);
}

/* what is only the depfile's, and there is none */
static void unused_options_find(Reading &reading, const Given &given)
{
    vroom::Storage &storage = reading.invocation.storage;
    if (reading.toolchain().target.system != vroom::System::Darwin &&
        !reading.architecture_word.empty())
        reading.unused_words.push_back(
            storage.text_join({"-arch ", reading.architecture_word}));
    if (reading.dependencies_only || reading.depfile_wanted)
        return;
    for (const OptionId id :
         {options.id("MT"), options.id("MQ"), options.id("MP")})
        if (given.has(id))
            reading.unused_words.push_back(storage.text_join(
                {options.prefix(),
                 options.all()[static_cast<size_t>(id)].name}));
}

static constexpr std::string_view target_feature_word = "-target-feature ";

/* what only one processor has, asked of another: said in the options' names */
static void machine_check(Reading &reading, std::string_view triple)
{
    using vroom::ProcessorChoice;
    const vroom::ProcessorChoices unsupported = vroom::choices_unsupported(
        reading.settings(), reading.toolchain().target);
    const bool is_a64 =
        reading.toolchain().target.architecture == vroom::Architecture::A64;
    std::string_view &branches =
        reading.unimplemented
            .words[static_cast<size_t>(Unimplemented::BranchProtectionA64)];
    std::string_view wrong;
    /* (arm64's features have no -m options: -maes is x86-64's) */
    if (unsupported.has(ProcessorChoice::CpuFeatures) ||
        (is_a64 && !reading.cpu_features.empty())) {
        for (uint32_t i = 0; i < reading.cpu_features.size(); i++)
            if ((is_a64 &&
                 !reading.feature_words[i].starts_with(target_feature_word)) ||
                !vroom::processor_feature_known(
                    reading.toolchain().target.architecture,
                    text_after(reading.cpu_features[i], 1)))
                wrong = reading.feature_words[i];
    } else if (unsupported.has(ProcessorChoice::CallThunks))
        wrong = "-mretpoline-external-thunk";
    else if (unsupported.has(ProcessorChoice::StrictAlignment))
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
        if (unsupported.has(ProcessorChoice::CodeModel) &&
            model.value == reading.settings().code_model)
            reading.report(Severity::Error,
                           "err_drv_unsupported_option_argument_for_target",
                           {"unsupported argument '", model.name,
                            "' to option '-mcmodel=' for target '", triple,
                            "'"});
    if (vroom::link_time_possible(reading.toolchain().target))
        reading.unimplemented.words[static_cast<size_t>(
            Unimplemented::LinkTimeOptimization)] = {};
    /* (the entry's room is made on x86-64) */
    if (is_a64 && reading.settings().patchable_entry.count)
        reading.unimplemented
            .words[static_cast<size_t>(Unimplemented::PatchableEntryA64)] =
            "-fpatchable-function-entry";
}

/* "C:\\a;C:\\b", with slashes */
static common::VspanRange<const std::string_view>
windows_list_read(std::string_view value, vroom::Storage &storage)
{
    common::Owned<common::vector<char>> text;
    text.append_range(value);
    for (char &c : text)
        if (c == '\\')
            c = '/';
    std::string_view rest = storage.text_copy({text.data(), text.size()});
    common::Owned<common::vector<std::string_view>> paths;
    while (!rest.empty()) {
        std::string_view path = text_cut(rest, ';');
        while (path.ends_with('/'))
            path.remove_suffix(1);
        if (!path.empty())
            paths.push_back(path);
    }
    return storage.array_copy<std::string_view>(paths);
}

/* what the environment says of where a Windows' parts are */
static void windows_places_read(vroom::WindowsPlaces &places,
                                vroom::Storage &storage,
                                const CommandLine &line)
{
    common::Owned<common::vector<std::string_view>> programs;
    for (const EnvironmentVariable &variable : line.environment) {
        const bool is_programs = variable.name == "ProgramFiles" ||
                                 variable.name == "ProgramFiles(x86)";
        if (is_programs)
            programs.append_range(windows_list_read(variable.value, storage));
        else if (variable.name == "INCLUDE")
            places.include_directories =
                windows_list_read(variable.value, storage);
        else if (variable.name == "LIB")
            places.library_directories =
                windows_list_read(variable.value, storage);
    }
    common::Owned<common::vector<std::string_view>> studios;
    for (const std::string_view studio : line.windows.visual_studios)
        studios.push_back(storage.text_copy(studio));
    places.visual_studios = storage.array_copy<std::string_view>(studios);
    places.kits = storage.text_copy(line.windows.kits);
    places.program_files = storage.array_copy<std::string_view>(programs);
}

/* what the environment says of where the target's system is */
static void places_read(Reading &reading, const CommandLine &line)
{
    vroom::Storage &storage = reading.invocation.storage;
    vroom::ToolchainRequest &toolchain = reading.toolchain();
    if (toolchain.target.system == vroom::System::Windows &&
        toolchain.target.abi == vroom::Abi::Microsoft)
        windows_places_read(toolchain.windows, storage, line);
    for (const EnvironmentVariable &variable : line.environment) {
        /* (clang ignores one that cannot be an SDK of its own) */
        if (toolchain.target.system == vroom::System::Darwin &&
            variable.name == "SDKROOT" && variable.value.starts_with('/') &&
            variable.value != "/")
            toolchain.sdk_directory = storage.text_copy(variable.value);
    }
}

/* Shared memory needs four features, and exceptions one: they are on before the
   command's own words, which may not take them back (clang) */
static void wasm_features_finish(Reading &reading)
{
    struct Need {
        bool is_asked;
        std::string_view word, feature;
    };
    const bool has_threads = reading.runtime().threads;
    const bool is_shared =
        reading.codegen().relocation == vroom::Relocation::PositionIndependent;
    const auto needs = std::to_array<Need>({
        {.is_asked = has_threads, .word = "-pthread", .feature = "+atomics"},
        {.is_asked = has_threads,
         .word = "-pthread",
         .feature = "+bulk-memory"},
        {.is_asked = has_threads,
         .word = "-pthread",
         .feature = "+mutable-globals"},
        {.is_asked = has_threads, .word = "-pthread", .feature = "+sign-ext"},
        {.is_asked = reading.settings().wasm_exceptions,
         .word = "-fwasm-exceptions",
         .feature = "+exception-handling"},
        {.is_asked = is_shared, .word = "-fPIC", .feature = "+mutable-globals"},
    });
    List<std::string_view> all, words;
    for (const Need &need : needs) {
        if (!need.is_asked)
            continue;
        all.push_back(need.feature);
        words.push_back(need.word);
        for (uint32_t i = 0; i < reading.cpu_features.size(); i++) {
            const std::string_view given = reading.cpu_features[i];
            if (given.starts_with('-') &&
                text_after(given, 1) == text_after(need.feature, 1))
                reading.report(
                    Severity::Error, "err_drv_argument_not_allowed_with",
                    {"invalid argument '", need.word, "' not allowed with '",
                     reading.feature_words[i], "'"});
        }
    }
    all.append_range(reading.cpu_features);
    words.append_range(reading.feature_words);
    reading.cpu_features = std::move(all);
    reading.feature_words = std::move(words);
}

/* -mgeneral-regs-only's features are x86-64's */
static void general_registers_drop(Reading &reading)
{
    List<std::string_view> kept, words;
    for (uint32_t i = 0; i < reading.cpu_features.size(); i++) {
        if (reading.feature_words[i] == general_registers_word)
            continue;
        kept.push_back(reading.cpu_features[i]);
        words.push_back(reading.feature_words[i]);
    }
    reading.cpu_features = std::move(kept);
    reading.feature_words = std::move(words);
}

/* "native" becomes the host's processor, whose features come before the
   command's own.  It stays where the target is another machine's */
static void native_resolve(Reading &reading, const CommandLine &line)
{
    vroom::Target &target = reading.toolchain().target;
    const bool is_cpu = target.cpu == "native";
    const bool is_tuning = target.tuning == "native";
    if ((!is_cpu && !is_tuning) || !line.host_processor)
        return;
    const vroom::HostProcessor host =
        line.host_processor(reading.invocation.storage);
    if (host.cpu.empty() || host.architecture != target.architecture)
        return;
    if (is_tuning)
        target.tuning = host.tuning;
    if (!is_cpu)
        return;
    target.cpu = host.cpu;
    List<std::string_view> all, words;
    all.append_range(host.features);
    for (uint32_t i = 0; i < host.features.size(); i++)
        words.push_back("-march=native");
    all.append_range(reading.cpu_features);
    words.append_range(reading.feature_words);
    reading.cpu_features = std::move(all);
    reading.feature_words = std::move(words);
}

/* arm64's names, as clang checks them, before the first use of one: a typo
   would be code for another processor.  What -march= says is what the
   processor has, also beside -mcpu= (clang) */
static void a64_names_check(Reading &reading)
{
    struct Given {
        std::optional<std::string_view> name;
        vroom::ProcessorName kind;
        std::string_view option;
    };
    const auto all = std::to_array<Given>({
        {.name = reading.architecture_name,
         .kind = vroom::ProcessorName::Architecture,
         .option = "-march="},
        {.name = reading.processor_name,
         .kind = vroom::ProcessorName::Processor,
         .option = "-mcpu="},
        {.name = reading.tuning_name,
         .kind = vroom::ProcessorName::Tuning,
         .option = "-mtune="},
    });
    const bool native_known = reading.toolchain().target.cpu != "native" &&
                              reading.toolchain().target.tuning != "native";
    if (reading.architecture_name && *reading.architecture_name != "native")
        reading.toolchain().target.cpu = *reading.architecture_name;
    for (const Given &given : all) {
        if (!given.name || (native_known && *given.name == "native"))
            continue;
        if (const auto unknown =
                vroom::a64_name_unknown(given.kind, *given.name))
            reading.report(Severity::Error,
                           "err_drv_unsupported_option_argument",
                           {"unsupported argument '", *unknown, "' to option '",
                            given.option, "'"});
    }
}

using MacosVersion = std::array<uint32_t, 3>;

static MacosVersion macos_version_read(std::string_view text)
{
    MacosVersion version{};
    for (uint32_t &part : version)
        if (!number_parse(text_cut(text, '.'), part))
            break;
    return version;
}

/* the macOS that has kernel 22 is 13.0; empty: none has it */
static std::string_view macos_of_kernel(Reading &reading,
                                        std::string_view kernel)
{
    const uint32_t major = macos_version_read(kernel)[0];
    if (major < 4)
        return {};
    std::array<char, 16> version{};
    if (major < 20)
        snprintf(version.data(), version.size(), "10.%u", major - 4);
    else /* (kernel 24 is macOS 15's, and 25 is 26's) */
        snprintf(version.data(), version.size(), "%u.0",
                 major < 25 ? major - 9 : major + 1);
    return reading.invocation.storage.text_copy(version.data());
}

/* A triple's macOS release holds over -mmacos-version-min; its kernel's yields
   to it (clang) */
static void macos_version_finish(Reading &reading, std::string_view triple)
{
    std::string_view &chosen = reading.toolchain().target.system_version;
    const SystemRelease release = target_triple_macos_release(triple);
    if (release.version.empty())
        return;
    if (release.is_kernel) {
        if (!chosen.empty())
            return;
        chosen = macos_of_kernel(reading, release.version);
        if (chosen.empty())
            reading.report(
                Severity::Error, "err_drv_invalid_darwin_version",
                {"invalid Darwin version number: darwin", release.version});
        return;
    }
    const MacosVersion version = macos_version_read(release.version);
    /* 26 came after 15, and was to be 16 */
    const bool is_early_name = version == MacosVersion{16};
    if (version[0] < 10 ||
        (version[0] > 15 && version[0] < 26 && !is_early_name))
        reading.report(Severity::Error, "err_drv_invalid_version_number",
                       {"invalid version number in '--target=", triple, "'"});
    if (is_early_name)
        warn(reading, "overriding-deployment-version",
             "warn_drv_overriding_deployment_version",
             {"overriding deployment version from '16' to '26.0'"});
    if (!chosen.empty() && macos_version_read(chosen) != version)
        warn(reading, "overriding-option", "warn_drv_overriding_option",
             {"overriding '", reading.system_version_word,
              "' option with '--target=", triple, "'"});
    chosen = is_early_name ? "26.0" : release.version;
}

/* What both a command and a question to it follow from.  The triple */
static std::string_view toolchain_finish(Reading &reading,
                                         const CommandLine &line)
{
    vroom::Storage &storage = reading.invocation.storage;
    vroom::ToolchainRequest &toolchain = reading.toolchain();
    if (toolchain.resource_directory.empty())
        toolchain.resource_directory =
            storage.text_copy(line.resource_directory);
    reading.runtime().is_cxx = reading.cxx_program;

    const std::string_view triple =
        reading.triple.empty() ? line.default_target : reading.triple;
    /* (clang says the name of a target that it does not know) */
    if (!target_triple_parse(triple, toolchain.target) &&
        (!reading.question || *reading.question == Question::SearchDirectories))
        reading.report(Severity::Error, "err_target_unknown_triple",
                       {"unknown target triple '", triple, "'"});
    /* a macOS compiler's word for the processor */
    if (toolchain.target.system == vroom::System::Darwin) {
        if (reading.architecture_word.starts_with("arm64"))
            toolchain.target.architecture = vroom::Architecture::A64;
        else if (reading.architecture_word == "x86_64")
            toolchain.target.architecture = vroom::Architecture::X64;
        macos_version_finish(reading, triple);
    }
    if (toolchain.target.architecture == vroom::Architecture::Wasm32 ||
        toolchain.target.architecture == vroom::Architecture::Wasm64)
        wasm_features_finish(reading);
    else
        reading.settings().wasm_exceptions = false;
    if (toolchain.target.architecture == vroom::Architecture::X64)
        reading.settings().general_registers_only = false; /* (features) */
    else
        general_registers_drop(reading);
    native_resolve(reading, line);
    for (const std::string_view feature : reading.target_features) {
        reading.cpu_features.push_back(feature);
        reading.feature_words.push_back(
            storage.text_join({target_feature_word, feature}));
    }
    if (toolchain.target.architecture == vroom::Architecture::A64)
        a64_names_check(reading);
    toolchain.target.triple = triple;
    toolchain.target.features =
        storage.array_copy<std::string_view>(reading.cpu_features);
    toolchain.prefixes = storage.array_copy<std::string_view>(reading.prefixes);
    places_read(reading, line);
    return triple;
}

static void finish(Reading &reading, std::string_view triple,
                   const Given &given)
{
    vroom::Invocation &invocation = reading.invocation;
    vroom::Storage &storage = invocation.storage;

    machine_check(reading, triple);
    invocation.action =
        reading.dependencies_only ? Action::Dependencies : reading.action;
    if (reading.scans_modules)
        invocation.action = Action::ModuleDependencies;
    vroom::PreprocessorOptions &preprocessor = invocation.preprocessor;
    preprocessor.threads = reading.runtime().threads;
    preprocessor.actions =
        storage.array_copy<vroom::MacroAction>(reading.macros);
    preprocessor.directories =
        storage.array_copy<vroom::IncludeDirectory>(reading.directories);
    preprocessor.embed_directories =
        storage.array_copy<std::string_view>(reading.embed_directories);
    preprocessor.shown_prefixes =
        storage.array_copy<common::PathPrefix>(reading.shown_prefixes);
    reading.settings().debug.prefixes =
        storage.array_copy<common::PathPrefix>(reading.debug_prefixes);
    invocation.cxx_library_directories =
        storage.array_copy<std::string_view>(reading.cxx_library_directories);
    preprocessor.missing_headers_taken = reading.missing_headers;
    if (reading.missing_headers && !reading.dependencies_only)
        reading.report(Severity::Error, "err_drv_mg_requires_m_or_mm",
                       {"option '-MG' requires '-M' or '-MM'"});
    invocation.codegen.settings.builtins_disabled =
        storage.array_copy<std::string_view>(reading.builtins_disabled);
    invocation.diagnostics.warnings =
        storage.array_copy<vroom::WarningChoice>(reading.warnings);
    invocation.diagnostics.expected.prefixes =
        storage.array_copy<std::string_view>(reading.expected_prefixes);

    if (invocation.inputs.empty())
        reading.report(Severity::Error, "err_drv_no_input_files",
                       {"no input files"});
    sources_finish(reading);
    link_finish(reading);
    unused_options_find(reading, given);
    unknown_warnings_warn(reading);
    ignored_options_warn(reading);
    unimplemented_warn(reading);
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
        common::buffer_append(&text, "  ");
        common::buffer_append(&text, option.dashes == Dashes::One ? "" : "-");
        common::buffer_append(&text, table.prefix());
        common::buffer_append(&text, option.name);
        common::buffer_append(&text, form_separator(option.form));
        common::buffer_append(&text, option.value);
        while (text.n < start + column)
            common::buffer_append(&text, " ");
        common::buffer_append(&text, option.help);
        for (size_t i = 0; i < option.choices.count; i++) {
            common::buffer_append(&text, i ? ", " : ": ");
            common::buffer_append(&text, option.choices.names[i]);
        }
        common::buffer_append(&text, "\n");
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
    if (words.size() > 3 && words[1] == module_scan_word && words[2] == "--") {
        reading.scans_modules = true;
        words.erase(words.begin(), words.begin() + 3);
    }
    if (!words.empty())
        reading.cxx_program = is_cxx_program(words[0]);
    Given given;
    words_read(reading, words, given);
    if (reading.quiet_part)
        unused_quiet_end(reading, {});
    /* -Wl,--version, and nothing to link */
    if (reading.invocation.inputs.empty() && reading.linker.question)
        reading.question = *reading.linker.question == Question::Help
                               ? Question::LinkerHelp
                               : Question::LinkerVersion;
    const bool is_told = reading.is_verbose && !reading.question &&
                         reading.invocation.inputs.empty();
    if (is_told)
        reading.question = Question::Version;
    /* (they outlive the words when there is no invocation) */
    Presentation &look = command.presentation;
    look.sarif_path = command.storage.text_copy(look.sarif_path);
    look.html_path = command.storage.text_copy(look.html_path);
    const std::string_view triple = toolchain_finish(reading, line);
    command.triple = command.storage.text_copy(triple);
    if (reading.question) {
        command_ask(reading, *reading.question, triple);
        /* (std::get can throw, and libc++'s way to is not linked everywhere) */
        if (auto *query = std::get_if<Query>(&command.request))
            query->is_told = is_told;
    } else {
        prefixed_directories_add(reading);
        sysroot_directories_add(reading);
        environment_read(reading, line);
        finish(reading, triple, given);
    }
    command_end(command);
    return command;
}

} // namespace command::clang
