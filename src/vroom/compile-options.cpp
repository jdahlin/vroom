/*
 * compile-options.cpp: a job as the preprocessor's and the front ends' options
 * (compile-options.h).  The code generator's are in generator-options.cpp.
 */
#include "compile-options.h"

#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "predefined-macros.h"

#include <string.h>
__attribute__((weak)) bool hack_image_on();
namespace vroom
{

PreprocessorSetup::~PreprocessorSetup()
{
    common::buffer_release(&macros);
    for (const char *path : absent)
        free(const_cast<char *>(path));
    absent.release();
}

const char *source_name(const CompileJob &job, Storage &storage)
{
    if (job.source.path == "-")
        return "<stdin>";
    return storage.text_copy(job.source.path).data();
}

/* ---- the search path ---- */

/* the same but for a '/' at the end */
static bool is_same_directory(std::string_view a, std::string_view b)
{
    while (a.size() > 1 && a.ends_with('/'))
        a.remove_suffix(1);
    while (b.size() > 1 && b.ends_with('/'))
        b.remove_suffix(1);
    return a == b;
}

/* The directories in the order they are searched, and where in it the kinds
   begin.  A system directory that a command names as its own too stays where the
   system has it: before the C++ library's, its #include_next would find
   nothing (clang and GCC) */
static void search_path_make(const CompileJob &job, Storage &storage,
                             PreprocessorSetup &setup)
{
    static constexpr auto order = std::to_array<IncludeKind>(
        {IncludeKind::Quote, IncludeKind::User, IncludeKind::System,
         IncludeKind::SystemLast});
    const IncludeKind of_language =
        std::holds_alternative<CxxOptions>(job.source.language)
            ? IncludeKind::SystemCxx
            : IncludeKind::SystemPlainC;
    List<IncludeDirectory> all;
    for (const IncludeKind kind : order) {
        if (kind == IncludeKind::SystemLast)
            for (const IncludeDirectory &directory : job.system_directories)
                all.push_back(directory);
        for (const IncludeDirectory &directory : job.preprocessor.directories) {
            const bool is_system_c = directory.kind == IncludeKind::SystemC &&
                                     kind == IncludeKind::System;
            if (directory.kind == kind || is_system_c)
                all.push_back(directory);
        }
        if (kind != IncludeKind::System)
            continue;
        for (const IncludeDirectory &directory : job.preprocessor.directories)
            if (directory.kind == of_language)
                all.push_back(directory);
    }
    for (const IncludeKind kind :
         {IncludeKind::Framework, IncludeKind::SystemFramework})
        for (const IncludeDirectory &directory : job.preprocessor.directories)
            if (directory.kind == kind)
                all.push_back(directory);

    pp::Opts &options = setup.options;
    int system_begin = -1;
    for (uint32_t i = 0; i < all.size(); i++) {
        const IncludeDirectory &directory = all[i];
        const char *path = storage.text_copy(directory.path).data();
        if (directory.kind == IncludeKind::Framework ||
            directory.kind == IncludeKind::SystemFramework) {
            setup.frameworks.push_back(path);
            continue;
        }
        const bool is_quote = directory.kind == IncludeKind::Quote;
        const bool is_user = directory.kind == IncludeKind::User;
        bool is_there = false;
        for (uint32_t k = 0; k < all.size() && !is_quote; k++) {
            const IncludeKind other = all[k].kind;
            const bool counts = other != IncludeKind::Quote &&
                                other != IncludeKind::Framework &&
                                other != IncludeKind::SystemFramework;
            /* an earlier one, or a system's behind a user's */
            const bool wins =
                k < i || (k > i && is_user && other != IncludeKind::User);
            is_there = is_there ||
                       (counts && wins &&
                        !(k < i && !is_user && other == IncludeKind::User) &&
                        is_same_directory(all[k].path, directory.path));
        }
        if (is_there)
            continue;
        const auto place = static_cast<int>(setup.directories.size());
        if (is_quote)
            options.nquote = place + 1;
        else if (!is_user && system_begin < 0)
            system_begin = place;
        /* (one run of them: the systems have theirs side by side) */
        if (directory.kind == IncludeKind::SystemC) {
            if (options.xc1 != place)
                options.xc0 = place;
            options.xc1 = place + 1;
        }
        setup.directories.push_back(path);
    }
    options.dirs = setup.directories.data();
    options.ndirs = static_cast<int>(setup.directories.size());
    options.nsys1 = (system_begin < 0 ? options.ndirs : system_begin) + 1;
    options.fwdirs = setup.frameworks.data();
    options.nfwdirs = static_cast<int>(setup.frameworks.size());
    for (const std::string_view path : job.preprocessor.embed_directories)
        setup.embed_directories.push_back(storage.text_copy(path).data());
    options.edirs = setup.embed_directories.data();
    options.nedirs = static_cast<int>(setup.embed_directories.size());
}

/* ---- the macros ---- */

static void text_add(common::Buffer &text, std::string_view part)
{
    common::buffer_append(&text, part.data(), part.size());
}

/* NAME, NAME=VALUE or NAME(ARGUMENTS)=VALUE as a #define */
static void definition_add(common::Buffer &text, std::string_view definition)
{
    const size_t equals = definition.find('=');
    std::string_view name = definition, value = "1";
    if (equals != definition.npos) {
        name.remove_suffix(definition.size() - equals);
        value = definition;
        value.remove_prefix(equals + 1);
    }
    text_add(text, "#define ");
    text_add(text, name);
    text_add(text, " ");
    text_add(text, value);
    text_add(text, "\n");
}

/* the definitions of `actions` */
static void definitions_add(common::VspanRange<const MacroAction> actions,
                            common::Buffer &text)
{
    for (const MacroAction &action : actions) {
        if (action.kind == MacroActionKind::Define) {
            definition_add(text, action.text);
        } else if (action.kind == MacroActionKind::Undefine) {
            text_add(text, "#undef ");
            text_add(text, action.text);
            text_add(text, "\n");
        }
    }
}

static void include_add(std::string_view path, common::Buffer &text)
{
    text_add(text, "#include \"");
    text_add(text, path);
    text_add(text, "\"\n");
}

/* its files: those of which only the macros are kept, then the others */
static void files_add(common::VspanRange<const MacroAction> actions,
                      PreprocessorSetup &setup)
{
    for (const MacroAction &action : actions) {
        if (action.kind != MacroActionKind::IncludeMacros)
            continue;
        setup.options.imacros = 1;
        text_add(setup.macros, "#__include_macros \"");
        text_add(setup.macros, action.text);
        text_add(setup.macros, "\"\n##\n");
    }
    for (const MacroAction &action : actions)
        if (action.kind == MacroActionKind::Include)
            include_add(action.text, setup.macros);
}

/* definitions first, then files: clang's order, whatever the command's was
   between the two.  The same for each layer, and the command's own last */
static void macros_make(const CompileJob &job, const CompileTarget &target,
                        Storage &storage, PreprocessorSetup &setup)
{
    common::Buffer &text = setup.macros;
    pp::Opts &options = setup.options;
    predefined_macros_append(job, target, text);
    options.predef_cmdl = static_cast<unsigned>(text.n);
    const auto own =
        actions_after(setup.layers, job.preprocessor.actions, storage);
    /* (the text from predef_incl on is read as a command line's files) */
    for (uint32_t i = 0; i < setup.layers.size(); i++) {
        const HeaderLayer &layer = setup.layers[i];
        definitions_add(layer.actions, text);
        if (i == 0)
            options.predef_incl = static_cast<unsigned>(text.n);
        files_add(layer.actions, setup);
        include_add(layer.header, text);
    }
    definitions_add(own, text);
    if (setup.layers.empty())
        options.predef_incl = static_cast<unsigned>(text.n);
    files_add(own, setup);
    setup.macros_size = text.n;
    /* (the lexers read ahead of the end) */
    static constexpr std::array<char, 256> padding{};
    common::buffer_append(&text, padding.data(), padding.size());
    options.predef = text.p;
}

/* a limit where 0 is none, as the engine has it: 0 is its default */
static int limit_of(uint32_t limit)
{
    return limit ? static_cast<int>(limit) : -1;
}

/* ---- the C++ front end ---- */

static cplusplus::FrontEndOptions front_end_options(const CompileJob &job,
                                                    const CxxOptions &cxx)
{
    const CFamilyOptions &family = cxx.family;
    const CxxInspection &inspection = job.inspection.cxx;
    return {
        .microsoft_extensions =
            *family.microsoft_extensions || *family.microsoft_compatibility,
        .microsoft_compatibility = *family.microsoft_compatibility,
        .declspec = family.declspec,
        .blocks = family.blocks,
        .trigraphs = family.trigraphs,
        .dollar_in_identifiers = family.dollar_in_identifiers,
        .char8_type = cxx.char8_type,
        .aligned_new = cxx.aligned_new,
        .sized_deallocation = cxx.sized_deallocation,
        /* (clang, whose diagnostics a source expects, analyses them all) */
        .uninstantiated_templates_checked =
            cxx.uninstantiated_templates_checked ||
            !job.diagnostics.expected.prefixes.empty(),
        .operator_names = cxx.operator_names,
        .matrix_types = cxx.matrix_types,
        .address_field_padding = cxx.address_field_padding,
        .new_checked = cxx.new_checked,
        .access_checked = cxx.access_checked,
        .copies_elided = cxx.copies_elided,
        .statics_thread_safe = cxx.statics_thread_safe,
        .exit_destructors_by_library = cxx.exit_destructors_by_library,
        .short_enumerations = family.short_enumerations,
        .packing = family.packing,
        .vector_conversions = family.vector_conversions,
        .template_depth = cxx.template_depth,
        .constexpr_depth = cxx.constexpr_depth,
        .constexpr_steps = cxx.constexpr_steps,
        .warnings = job.diagnostics.warnings,
        .warnings_off = job.diagnostics.warnings_off,
        .pedantic_errors = job.diagnostics.pedantic_errors,
        .outputs = inspection.outputs,
        .only_lexical_diagnostics = inspection.only_lexical_diagnostics,
        .parser_fallbacks = inspection.parser_fallbacks,
        .analysis_statistics = inspection.statistics,
        .analysis_notes = inspection.notes,
        .speculation_limit = inspection.speculation_limit,
    };
}

/* ---- the preprocessor ---- */

static void expected_set(const ExpectedDiagnostics &expected,
                         const LayerOutputs &outputs, Storage &storage,
                         PreprocessorSetup &setup)
{
    pp::Opts &options = setup.options;
    common::Owned<common::vector<const char *>> prefixes;
    for (const std::string_view prefix : expected.prefixes)
        prefixes.push_back(storage.text_copy(prefix).data());
    options.verify_prefixes =
        storage.array_copy<const char *>(prefixes).begin();
    options.verify_prefix_count = static_cast<int>(prefixes.size());
    options.verify_ignored = (expected.errors_ignored ? 1U : 0) |
                             (expected.warnings_ignored ? 2U : 0) |
                             (expected.remarks_ignored ? 4U : 0) |
                             (expected.notes_ignored ? 8U : 0);
    options.verify_problems = &setup.unexpected;
    options.verify_messages = outputs.messages;
}

static void language_set(const CompileJob &job, const CompileTarget &target,
                         PreprocessorSetup &setup)
{
    pp::Opts &options = setup.options;
    const CFamilyOptions *family = nullptr;
    if (const auto *c = std::get_if<COptions>(&job.source.language)) {
        family = &c->family;
        const int standard = c_standard_number(c->standard);
        options.c23 = standard == 23;
        options.c89 = standard == 89 && !c->gnu_extensions;
        options.no_universal_names = standard == 89;
        options.no_digraphs = options.c89 && c->standard == CStandard::C89;
    } else if (const auto *cxx =
                   std::get_if<CxxOptions>(&job.source.language)) {
        family = &cxx->family;
        options.cxx = cxx_standard_number(cxx->standard);
        options.no_operator_names = !cxx->operator_names;
        options.ms_pragma = target.is_microsoft();
        cplusplus::feature_queries_set(&options, cxx->gnu_extensions,
                                       setup.front_end);
        if (!cxx->exceptions)
            options.cxx_dialect |= pp::CxxDialectNoExceptions;
        if (!cxx->rtti)
            options.cxx_dialect |= pp::CxxDialectNoRtti;
        if (target.is_x64())
            options.x86_features = &target.features;
    } else if (const auto *assembler =
                   std::get_if<AssemblerOptions>(&job.source.language)) {
        options.asm_mode = 1;
        options.split_dollars = !assembler->dollar_in_identifiers;
    }
    options.trigraphs = family && *family->trigraphs;
    options.unsigned_char =
        family ? !*family->signed_char : target.is_a64() && !target.is_darwin();
}

/* what preprocessed text says of where a line was */
static int line_markers(const CompileJob &job)
{
    const bool is_assembler =
        std::holds_alternative<AssemblerOptions>(job.source.language);
    /* (the assembler reads them, for its messages' lines) */
    const bool is_text =
        job.action == CompileAction::Preprocess ||
        job.action == CompileAction::ModuleDependencies ||
        (is_assembler && (job.action == CompileAction::Object ||
                          job.action == CompileAction::Assembly));
    if (!is_text || !job.preprocessor.line_markers ||
        !job.inspection.tokens.compared.empty() ||
        job.preprocessor.macro_listing == MacroListing::Only)
        return 0;
    return job.preprocessor.predefined_macros ? 1 : 2;
}

void preprocessor_setup(const CompileJob &job, const CompileTarget &target,
                        const SourceText &source, const LayerOutputs &outputs,
                        Storage &storage, PreprocessorSetup &setup)
{
    const PreprocessorOptions &asked = job.preprocessor;
    pp::Opts &options = setup.options;
    options.main = source_name(job, storage);
    options.main_src = hack_image_on && hack_image_on() ? "" : source.text;
    options.main_len = hack_image_on && hack_image_on() ? 0 : source.size;
    options.cwd = storage.text_copy(job.place.directory).data();
    options.listing_fd = outputs.listing;
    options.errfd = -1; /* (the records are read, not written) */
    options.diag_color = -1;
    options.diag_format = diag::FormatRecords;
    options.diag_unicode = job.diagnostics.unicode_drawings;
    options.macro_bt_limit = job.diagnostics.macro_notes
                                 ? static_cast<int>(job.diagnostics.macro_notes)
                                 : -1;
    options.failed_unit_kept = true;
    if (job.diagnostics.error_limit)
        options.error_limit = limit_of(*job.diagnostics.error_limit);
    options.spell_limit = job.diagnostics.spelling_corrected
                              ? limit_of(job.diagnostics.spelling_limit)
                              : -2;
    options.fatal_continue = job.action == CompileAction::Preprocess ||
                             job.action == CompileAction::Dependencies ||
                             job.action == CompileAction::ModuleDependencies;
    options.target = target.preprocessor_target;
    options.target_triple = job.target.triple.empty()
                                ? target.triple
                                : storage.text_copy(job.target.triple).data();
    const auto order = predefined_macros_order(target);
    options.dd_order = order.begin();
    options.ndd_order = static_cast<int>(order.size());
    options.has_epoch = 1;
    options.epoch = job.time;
    options.dump_defines = asked.macro_listing == MacroListing::Beside;
    options.comments = asked.keep_comments;
    options.missing_taken = asked.missing_headers_taken;
    options.show_includes = asked.includes_listed;
    options.show_skipped_includes = asked.skipped_includes_listed;
    options.markers = line_markers(job);
    options.deps = 1; /* a result has all that was read */
    options.absent = &setup.absent;
    /* (a header that the cache replays says neither what it looked for and did
       not find, nor how its tokens touch) */
    options.no_header_cache = 1;
    options.shown_prefixes = asked.shown_prefixes;
    search_path_make(job, storage, setup);
    options.warnings = job.diagnostics.warnings;
    options.warnings_off = job.diagnostics.warnings_off;
    if (!job.diagnostics.expected.prefixes.empty())
        expected_set(job.diagnostics.expected, outputs, storage, setup);
    if (const auto *cxx = std::get_if<CxxOptions>(&job.source.language)) {
        setup.front_end = front_end_options(job, *cxx);
        common::Owned<common::vector<cplusplus::ModuleSource>> modules;
        for (const ModuleSource &module : cxx->modules)
            modules.push_back({.name = module.name,
                               .path = storage.text_copy(module.path).data()});
        setup.front_end.modules =
            storage.array_copy<cplusplus::ModuleSource>(modules);
    }
    language_set(job, target, setup);
    if (std::holds_alternative<RustOptions>(job.source.language)) {
        /* only the code generator's messages go through it */
        options.predef = "";
        options.main_src = "";
        options.main_len = 0;
        options.asm_mode = options.split_dollars = 0;
        return;
    }
    macros_make(job, target, storage, setup);
}

/* ---- the front ends ---- */

} // namespace vroom
__attribute__((weak)) void hack_boundary();
namespace vroom
{
static void hack_stop(void *, const char **path, const char **)
{
    hack_boundary();
    *path = strdup(*path);
}
cplusplus::CompileOptions cxx_options(const CompileJob &job,
                                      const PreprocessorSetup &setup,
                                      const SourceText &source,
                                      const LayerOutputs &outputs,
                                      Storage &storage)
{
    const auto *cxx = std::get_if<CxxOptions>(&job.source.language);
    cplusplus::CompileOptions options = {};
    options.path = source_name(job, storage);
    options.text = source.text;
    options.text_length = source.size;
    options.directory = setup.options.cwd;
    options.edition = setup.options.cxx;
    if (cxx) {
        options.gnu = cxx->gnu_extensions;
        options.objective_cxx = cxx->objective;
    }
    options.predefines = setup.macros.p;
    options.predefines_length = setup.macros_size;
    options.search = &setup.options;
    options.messages = outputs.messages;
    options.errfd = outputs.listing;
    options.options = &setup.front_end;
    options.embed_directories = setup.embed_directories.data();
    options.embed_directory_count =
        static_cast<int>(setup.embed_directories.size());
    options.preprocessed_input = job.source.is_preprocessed;
    options.module_unit = job.source.is_module_unit;
    if (hack_image_on && hack_image_on()) {
        static bool missed;
        options.boundary = hack_stop;
        options.boundary_missed = &missed;
    }
    return options;
}

/* `text`, and a NUL, which ends each thing said of a crate */
static void ended_add(List<char> &to, std::string_view text)
{
    to.append_range(text);
    to.push_back(0);
}

static std::string_view kept_text(Storage &storage, const List<char> &text)
{
    if (text.empty())
        return {};
    return storage.text_copy({text.data(), text.size()});
}

static rust::LevelOption level_option(RustLintLevel level)
{
    switch (level) {
    case RustLintLevel::Allow:
        return rust::LevelOption::Allow;
    case RustLintLevel::Warn:
        return rust::LevelOption::Warn;
    case RustLintLevel::Deny:
        return rust::LevelOption::Deny;
    case RustLintLevel::Forbid:
        return rust::LevelOption::Forbid;
    case RustLintLevel::ForceWarn:
        return rust::LevelOption::Always;
    case RustLintLevel::Highest:
        break;
    }
    return rust::LevelOption::Highest;
}

static rust::ExternalOption external_option(RustExternalKind kind)
{
    switch (kind) {
    case RustExternalKind::Path:
        return rust::ExternalOption::Path;
    case RustExternalKind::Edition:
        return rust::ExternalOption::Edition;
    case RustExternalKind::Option:
        return rust::ExternalOption::Option;
    case RustExternalKind::Use:
        return rust::ExternalOption::Use;
    case RustExternalKind::Variable:
        return rust::ExternalOption::Variable;
    case RustExternalKind::Condition:
        break;
    }
    return rust::ExternalOption::Condition;
}

static uint32_t edition_year(RustEdition edition)
{
    switch (edition) {
    case RustEdition::Rust2015:
        return 2015;
    case RustEdition::Rust2018:
        return 2018;
    case RustEdition::Rust2021:
        return 2021;
    case RustEdition::Rust2024:
        break;
    }
    return 2024;
}

rust::CompileOptions rust_options(const CompileJob &job,
                                  const CompileTarget &target,
                                  const SourceText &source,
                                  const LayerOutputs &outputs, Storage &storage)
{
    const auto *asked = std::get_if<RustOptions>(&job.source.language);
    List<char> conditions, attributes, externals, levels, paths, objects;
    for (const std::string_view condition : asked->conditions)
        ended_add(conditions, condition);
    /* (std's start asks for it) */
    static constexpr auto broken_pipes = std::to_array<std::string_view>(
        {"", "__on_broken_pipe=\"kill\"", "__on_broken_pipe=\"error\"",
         "__on_broken_pipe=\"inherit\""});
    if (asked->broken_pipe != RustBrokenPipe::Unsaid)
        ended_add(conditions,
                  broken_pipes[static_cast<size_t>(asked->broken_pipe)]);
    for (const std::string_view attribute : asked->attributes)
        ended_add(attributes, attribute);
    for (const RustExternal &external : asked->externals) {
        externals.push_back(static_cast<char>(external_option(external.kind)));
        externals.append_range(external.crate);
        externals.push_back('=');
        ended_add(externals, external.value);
    }
    for (const RustLint &lint : asked->lints) {
        levels.push_back(static_cast<char>(level_option(lint.level)));
        ended_add(levels, lint.lint);
    }
    for (const RustRemap &remap : asked->remaps) {
        std::string_view option = "--remap-path-prefix=";
        if (remap.kind == RustRemapKind::Scope)
            option = "--remap-path-scope=";
        paths.append_range(option);
        ended_add(paths, remap.value);
    }
    for (const std::string_view object : asked->crate_objects)
        ended_add(objects, object);
    const char *sysroot = nullptr;
    if (!asked->sysroot.empty())
        sysroot = storage.text_copy(asked->sysroot).data();
    const char *library_image = nullptr;
    if (!asked->library_image.empty())
        library_image = storage.text_copy(asked->library_image).data();
    const char *library_object = nullptr;
    if (!asked->library_object.empty())
        library_object = storage.text_copy(asked->library_object).data();
    static_assert(static_cast<int>(RustPart::StandardLibrary) ==
                  static_cast<int>(rust::MadePart::StandardLibrary));
    static_assert(static_cast<int>(RustDebugFormat::None) ==
                  static_cast<int>(rust::DebugFormat::None));
    return {.path = source_name(job, storage),
            .text = source.text,
            .text_length = source.size,
            .directory = storage.text_copy(job.place.directory).data(),
            .sysroot = sysroot,
            .library_image = library_image,
            .library_object = library_object,
            .crate_objects = kept_text(storage, objects),
            .part = static_cast<rust::MadePart>(asked->part),
            .edition = edition_year(asked->edition),
            .configuration = kept_text(storage, conditions),
            .attributes = kept_text(storage, attributes),
            .externals = kept_text(storage, externals),
            .levels = kept_text(storage, levels),
            .is_library = asked->crate == RustCrate::Library ||
                          asked->part == RustPart::StandardLibrary,
            .is_macros = asked->crate == RustCrate::ProceduralMacros,
            .is_test = asked->tests,
            .panic_aborts = asked->panic_aborts,
            .checks = {.has_debug_assertions = *asked->debug_assertions,
                       .overflow = *asked->overflow_checks,
                       .contracts = asked->contract_checks,
                       .misuse = *asked->unsafe_checks},
            .paths = kept_text(storage, paths),
            .debug_format = static_cast<rust::DebugFormat>(asked->debug_format),
            .is_msvc = target.is_microsoft(),
            .messages = outputs.messages,
            .errfd = -1};
}

} // namespace vroom
