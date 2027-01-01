/*
 * compile.cpp: the stages of a compile (compile.h).
 *
 *   source_read -> unit_open -> preprocess | compile_code -> assemble
 *     -> object_make -> dependencies -> outputs
 *
 * The layers end a job that cannot go on by a jump (common/fail.h), which runs
 * no destructor: job_guarded() is the one place it lands.  All that a stage has to
 * give back is in Compile, which is outside of it.
 */
#include "image-run.h"
#include "compile.h"

#include <algorithm>
#include <array>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <utility>

#include "arch/wasm/as/wasmas.h"
#include "arch/wasm/features.h"
#include "as/as.h"
#include "codegen/emit.h"
#include "common/buffer.h"
#include "common/digest.h"
#include "common/fail.h"
#include "common/hash-table.h"
#include "frontend/cplusplus/owned.h"
#include "compile-options.h"
#include "compile-target.h"
#include "depfile.h"
#include "diagnostic-collect.h"
#include "forgotten-headers.h"
#include "job-boundary.h"
#include "link-time.h"
#include "module-units.h"
#include "obj/obj.h"
#include "output-files.h"
#include "path.h"
#include "token-inspection.h"
#include "port/file.h"
#include "port/path.h"
#include "port/sync.h"
#include "vroom/serialize.h"

namespace vroom
{

/* ---- workspaces ---- */

/* An assembler and an object, which are dear to make and have no end: kept for
   the process, and used again by whichever job comes next */
struct Workspace {
    as::Context *assembler = nullptr;
    obj::ElfObj *object = nullptr;
    Workspace *next = nullptr;
};

static port::Mutex workspace_mutex = PORT_MUTEX_INIT;
static Workspace *workspaces_free;

static Workspace *workspace_take()
{
    {
        const port::Lock lock(workspace_mutex);
        if (Workspace *found = workspaces_free) {
            workspaces_free = found->next;
            return found;
        }
    }
    auto *made =
        static_cast<Workspace *>(common::allocated(malloc(sizeof(Workspace))));
    *made = {.assembler = as::as_new(), .object = obj::elf_new()};
    return made;
}

static void workspace_give(Workspace *workspace)
{
    as::message_sink_set(workspace->assembler, nullptr);
    const port::Lock lock(workspace_mutex);
    workspace->next = workspaces_free;
    workspaces_free = workspace;
}

/* ---- a compile's state ---- */

namespace
{
/* a name of the library, and the header of it that the unit does not include */
struct ForgottenUse {
    std::string_view header, name;
    SourceLocation at;
    bool is_late = false; /* the unit includes it, behind the use */
};

struct Compile {
    Compile(const CompileJob &its_job, CompileResult &its_result)
        : job(its_job), result(its_result),
          precompiles(its_job.source.is_header &&
                      its_job.action >= CompileAction::Assembly)
    {
        /* the header is analysed; its output is how to do that again */
        if (precompiles)
            job.action = CompileAction::Check;
    }
    Compile(const Compile &) = delete;
    Compile &operator=(const Compile &) = delete;
    ~Compile()
    {
        if (module_text)
            pp::pp_close(module_text);
        free(wasm_object);
        free(translated);
        free(macros);
        common::buffer_release(&link_job);
        if (workspace)
            workspace_give(workspace);
    }

    CompileJob job;
    CompileResult &result;
    bool precompiles;
    uint32_t threads = 1;               /* the code generator's */
    bool replays_headers = false;       /* SessionOptions::replays_headers */
    bool is_last = false;               /* CompileRun::is_last */
    codegen::LinkUnit *saved = nullptr; /* CompileRun::unit */
    /* where to say which headers the unit forgot, or null: it is not asked */
    List<ForgottenUse> *forgotten = nullptr;
    Storage *forgotten_text = nullptr;
    HeaderBoundary *boundary = nullptr; /* CompileRun::boundary, until it was
                                           reached */
    common::Buffer link_job = {};       /* what the link compiles the unit by */
    CompileTarget target;
    Storage storage;

    MessageCollector messages;
    LastWords last_words;
    ScratchFile assembly; /* open when something goes there */
    LayerOutputs layer_outputs = {.messages = &messages.sink()};
    port::MappedFile source_mapped;
    List<char> source_text; /* padded, when it is read here */
    SourceText source;
    PreprocessorSetup setup;

    pp::Context *unit = nullptr;
    pp::Context *module_text = nullptr; /* the unit read again as text */
    List<uint8_t> module_file;
    Workspace *workspace = nullptr;
    /* from malloc */
    uint8_t *wasm_object = nullptr;
    size_t wasm_object_size = 0;
    char *translated = nullptr;
    char *macros = nullptr;

    /* the main output: these bytes, or what `assembly` has */
    List<uint8_t> main;
    bool has_main = false;
    bool failed = false; /* by the front end's own word */

    /* the comments of the source say what is right: what differs from them
       is an error, and the source's own errors are none */
    bool compares_expected() const
    {
        return !job.diagnostics.expected.prefixes.empty();
    }
    bool is_assembler() const
    {
        return std::holds_alternative<AssemblerOptions>(job.source.language);
    }
    bool is_rust() const
    {
        return std::holds_alternative<RustOptions>(job.source.language);
    }
};
} // namespace

static void bytes_add(List<uint8_t> &to, const void *from, size_t size)
{
    const auto *bytes = static_cast<const uint8_t *>(from);
    to.append_range(common::VspanRange<const uint8_t>(bytes, bytes + size));
}

/* ---- what cannot be done yet ---- */

static Status supported(Compile &compile)
{
    const CompileJob &job = compile.job;
    std::string_view missing;
    for (const GivenFile &file : job.place.given_files)
        if (file.path != job.source.path)
            missing = "compiling with the contents of an included file given";
    if (compile.is_rust() && job.action == CompileAction::Preprocess)
        missing = "preprocessing Rust";
    const auto *cxx = std::get_if<CxxOptions>(&job.source.language);
    if (cxx && job.inspection.layouts_listed)
        missing = "checking the layouts of C++ types";
    if (cxx && cxx->asynchronous_exceptions &&
        job.target.abi == Abi::Microsoft) /* (elsewhere it means nothing) */
        missing = "running destructors for a fault";
    if (missing.empty())
        return Status::Ok;
    return unimplemented(compile.result.diagnostics, missing);
}

/* ---- the source ---- */

/* no regular file: read to its end, since it cannot be mapped or read twice */
static bool stream_read(const char *path, List<char> &text)
{
    static constexpr size_t step = 65536;
    const int handle = port::file_open_read(path);
    if (handle < 0)
        return false;
    ptrdiff_t got = 0;
    int error = 0;
    do {
        const size_t size = text.size();
        text.resize_for_overwrite(size + step);
        got = port::file_read_bytes(handle, text.data() + size, step);
        error = errno;
        text.resize(size + (got > 0 ? static_cast<size_t>(got) : 0));
    } while (got > 0 || (got < 0 && error == EINTR));
    port::file_close(handle);
    errno = error;
    return got == 0;
}

/* the assembler reads a .s itself, and reads ahead of its end */
static constexpr size_t source_padding = 64;
static constexpr int64_t largest_source = int64_t{1} << 31;

static Status source_read(Compile &compile)
{
    const SourceInput &source = compile.job.source;
    if (compile.saved) {
        compile.source = {.text = "", .size = 0};
        return Status::Ok;
    }
    for (const GivenFile &file : compile.job.place.given_files)
        compile.source = {.text =
                              file.content.data() ? file.content.data() : "",
                          .size = file.content.size()};
    const bool is_whole = (compile.is_assembler() && source.is_preprocessed) ||
                          source.is_module_file;
    if (compile.source.text) {
        if (!is_whole)
            return Status::Ok;
        compile.source_text.append_range(
            std::string_view(compile.source.text, compile.source.size));
    } else {
        if (source.path == "-")
            return refuse(compile.result.diagnostics, Status::Failed,
                          "source-unreadable",
                          {"the text of standard input was not given"});
        const char *path =
            path_in(compile.job.place.directory, source.path, compile.storage);
        port::FileStat information{};
        const bool is_there = !port::path_stat(path, &information);
        /* (a missing one too: the message is made here) */
        const bool is_regular =
            is_there && port::mode_is_regular(information.st_mode);
        /* (the lexer's places are 32 bits wide) */
        if (is_regular && information.st_size >= largest_source)
            return refuse(compile.result.diagnostics, Status::Failed,
                          "source-too-large",
                          {source.path, ": file too large (2 GB or more)"});
        if (is_regular && !is_whole)
            return Status::Ok;
        if (!is_there || port::mode_is_directory(information.st_mode) ||
            !stream_read(path, compile.source_text)) {
            const char *reason = is_there ? strerror(EISDIR) : strerror(ENOENT);
            if (is_there && !port::mode_is_directory(information.st_mode))
                reason = strerror(errno);
            return refuse(compile.result.diagnostics, Status::SystemFailed,
                          "source-unreadable",
                          {"cannot read '", source.path, "': ", reason});
        }
    }
    const size_t size = compile.source_text.size();
    compile.source_text.resize(size + source_padding);
    compile.source = {.text = compile.source_text.data(), .size = size};
    if (source.is_module_file)
        return module_file_open(compile.job, compile.source,
                                compile.result.diagnostics);
    return Status::Ok;
}

/* ---- the stages behind the boundary ---- */

/* the main output is a layer's text: assembly, or an answer in its place */
static bool makes_text(const CompileJob &job)
{
    return job.action == CompileAction::Assembly ||
           job.inspection.layouts_listed ||
           (std::holds_alternative<CxxOptions>(job.source.language) &&
            !job.inspection.cxx.outputs.empty()) ||
           tokens_inspected(job.inspection.tokens);
}

static void workspace_set(Compile &compile)
{
    compile.workspace = workspace_take();
}

static void unit_open(Compile &compile)
{
    compile.unit = pp::pp_open(&compile.setup.options);
    if (!compile.unit) {
        /* (why: said once more by opening it) */
        const int file = port::file_open_read(
            path_in(compile.job.place.directory, compile.job.source.path,
                    compile.storage));
        const int reason = errno;
        if (file >= 0)
            port::file_close(file);
        refuse(compile.result.diagnostics, Status::SystemFailed,
               "source-unreadable",
               {"cannot read '", compile.job.source.path,
                "': ", file < 0 ? strerror(reason) : "it changed"});
    }
    compile.failed = !compile.unit || pp::open_failed(compile.unit);
}

/* the tokens to the end: which files are read, and the errors */
static void unit_drain(pp::Context *unit)
{
    pp::Ptok token{};
    do
        pp::token_next(unit, &token);
    while (token.kind != lex::LexTokenEof);
}

/* -E's text; an assembler's source goes on from it */
static void preprocess(Compile &compile)
{
    const char *text = nullptr;
    size_t size = 0;
    pp::text_render(compile.unit, &text, &size);
    if (compile.job.preprocessor.macro_listing == MacroListing::Only &&
        compile.job.action == CompileAction::Preprocess) {
        pp::macros_dump(compile.unit, &compile.macros, &size);
        text = compile.macros;
    }
    bytes_add(compile.main, text, size);
    compile.has_main = true;
}

static void modules_scan(Compile &compile)
{
    const char *text = nullptr;
    size_t size = 0;
    pp::text_render(compile.unit, &text, &size);
    module_dependencies_write(compile.job, {text, size}, compile.main);
    compile.has_main = true;
}

/* ... of a module unit that compiled: the file for those that import it.  The
   compile has read its tokens, so it is preprocessed once more, as text; its
   warnings were given then */
static void module_file_make(Compile &compile)
{
    pp::Opts options = compile.setup.options;
    options.markers = 1;
    options.warnings_off = true;
    options.absent = nullptr;
    compile.module_text = pp::pp_open(&options);
    if (!compile.module_text)
        return;
    pp::fatal_jump_set(compile.module_text, common::job_context_get().exit);
    const char *text = nullptr;
    size_t size = 0;
    pp::text_render(compile.module_text, &text, &size);
    if (module_file_write(compile.job, {text, size}, compile.module_file))
        return;
    compile.failed = true;
    compile.result.diagnostics.add(
        {.severity = Severity::Error,
         .id = "module-interface",
         .message = "missing 'export module' declaration in module interface "
                    "unit",
         .location = {
             .path = compile.job.source.path, .line = 1, .column = 1}});
}

/* the bytes of the object in the workspace */
static void object_make(Compile &compile)
{
    obj::ElfObj *object = compile.workspace->object;
    const bool is_macho = compile.target.is_darwin();
    const size_t size =
        is_macho ? obj::macho_finish(object) : obj::elf_finish(object);
    if (!size || object->has_err)
        common::job_fail(object->err[0] ? object->err
                                        : "cannot lay out the object");
    compile.main.clear();
    compile.main.resize_for_overwrite(size);
    if (is_macho)
        obj::macho_emit(object, compile.main.data());
    else
        obj::elf_emit(object, compile.main.data());
    compile.has_main = true;
}

static void assemble_wasm(Compile &compile, const SourceText &text)
{
    constexpr uint32_t table_features =
        wasm::FeatureReferenceTypes | wasm::FeatureCallIndirectOverlong;
    const CompileTarget &target = compile.target;
    const wasm::AssembleOptions options = {
        .wasm32 = target.target.architecture == Architecture::Wasm32,
        .emscripten = target.target.system == System::Emscripten,
        .mvp_call_indirect = !(target.wasm_features & table_features),
        .file_name = source_name(compile.job, compile.storage),
        .directory =
            compile.storage.text_copy(compile.job.place.directory).data()};
    std::array<char, 512> message{};
    if (wasm::assemble_with(text.text, text.size, options, &compile.wasm_object,
                            &compile.wasm_object_size, message.data(),
                            message.size())) {
        compile.failed = true;
        refuse(compile.result.diagnostics, Status::Failed, "assembler",
               {options.file_name, ":", std::string_view(message.data())});
        return;
    }
    compile.main.clear();
    bytes_add(compile.main, compile.wasm_object, compile.wasm_object_size);
    compile.has_main = true;
}

/* `text` has zeros behind it */
static void assemble(Compile &compile, SourceText text)
{
    const CompileJob &job = compile.job;
    const CompileTarget &target = compile.target;
    if (target.is_wasm()) {
        assemble_wasm(compile, text);
        return;
    }
    Storage &storage = compile.storage;
    as::Context *assembler = compile.workspace->assembler;
    obj::ElfObj *object = compile.workspace->object;
    const auto &options = *std::get_if<AssemblerOptions>(&job.source.language);
    const DebugOptions &debug = job.codegen.settings.debug;
    const char *directory = storage.text_copy(job.place.directory).data();

    as::include_directory_set(assembler, directory);
    as::dwarf_producer_set(assembler,
                           debug.producer.empty()
                               ? nullptr
                               : storage.text_copy(debug.producer).data());
    as::dwarf_version_set(assembler, debug.dwarf_version);
    as::no_executable_stack_set(assembler, !options.executable_stack);
    as::branch_targets_marked_set(assembler, options.branch_targets_marked);
    const char *debug_directory = nullptr;
    if (debug.level != DebugInfo::None)
        debug_directory = debug.directory.empty()
                              ? directory
                              : storage.text_copy(debug.directory).data();
    as::debug_directory_set(assembler, debug_directory, debug.prefixes);
    obj::elf_set_machine(object,
                         target.is_x64() ? obj::EmX8664 : obj::EmAarch64);
    if (target.is_windows())
        obj::set_format(object, obj::ObjCoff);
    else if (target.is_darwin())
        obj::set_format(object, obj::ObjMachO);
    else
        obj::set_format(object, obj::ObjElf);
    obj::set_coff_msvc(object, target.is_microsoft());

    if (target.is_darwin()) {
        size_t size = 0;
        compile.translated =
            as::macho_dialect_translate(text.text, text.size, &size);
        if (compile.translated)
            text = {.text = compile.translated, .size = size};
    }
    const char *message = nullptr;
    if (options.warnings_refused)
        compile.messages.warnings_refuse();
    as::message_sink_set(assembler, compile.layer_outputs.messages);
    if (as::run(assembler, object, text.text, text.size,
                source_name(job, storage), &message) ||
        compile.messages.has_error()) {
        compile.failed = true;
        return;
    }
    object_make(compile);
}

/* a .S: its text, then its object */
static void preprocess_and_assemble(Compile &compile)
{
    preprocess(compile);
    if (pp::error_count(compile.unit))
        return;
    static constexpr std::array<uint8_t, source_padding> padding{};
    const size_t size = compile.main.size();
    bytes_add(compile.main, padding.data(), padding.size());
    const void *text = compile.main.data();
    assemble(compile, {.text = static_cast<const char *>(text), .size = size});
}

/* the object of a unit that a compile wrote for the link */
static void saved_unit_compile(Compile &compile, const cc::Options &options)
{
    cc::Unit *unit = nullptr;
    if (const char *wrong =
            compile.saved->read(compile.unit, &options, &unit)) {
        compile.failed = true;
        refuse(compile.result.diagnostics, Status::Failed, "link-time-unit",
               {wrong});
    } else {
        compile.failed = codegen::codegen_built_unit_emit(unit) != 0;
    }
    codegen::codegen_built_unit_close(unit);
}

/* ---- the header boundary (vroom/header-boundary.h) ---- */

/* Only a job that has made and opened nothing before its source: what a process
   forked at the stop writes to must be its own */
static bool stops_at_boundary(const Compile &compile)
{
    const CompileJob &job = compile.job;
    return std::holds_alternative<CxxOptions>(job.source.language) &&
           (job.action == CompileAction::Object ||
            job.action == CompileAction::Check) &&
           !compile.precompiles && !compile.saved &&
           !job.codegen.settings.at_link_time &&
           job.inspection == InspectionOptions{} &&
           !job.preprocessor.includes_listed && !job.source.is_module_file;
}

namespace
{
struct AtBoundary {
    Compile &compile;
    cc::Options &options;
};
} // namespace

/* cplusplus::CompileOptions::boundary */
static void boundary_reached(void *context, const char **path,
                             const char **definitions)
{
    const auto &at = *static_cast<const AtBoundary *>(context);
    Compile &compile = at.compile;
    HeaderBoundary &boundary = *compile.boundary;
    compile.boundary = nullptr;
    /* (files that the unit may not include: its own __COUNTER__ begins at 0) */
    if (pp::names_time_or_main(compile.unit) ||
        (boundary.watch && pp::counter_value(compile.unit)))
        boundary.missed = true;

    Diagnostics so_far;
    records_collect(*pp::diagnostics(compile.unit), so_far);
    compile.messages.give(so_far);
    common::Owned<common::vector<const char *>> read, absent;
    pp::prefix_file_names(compile.unit, &read);
    /* a precompiled header's file, which the preprocessor does not know */
    for (const FileRead &file : compile.result.dependencies.read)
        read.push_back(compile.storage.text_copy(file.path).data());
    for (const char *name : compile.setup.absent)
        absent.push_back(name);
    for (const std::string_view name : compile.result.dependencies.absent)
        absent.push_back(compile.storage.text_copy(name).data());
    const PreprocessorSetup &setup = compile.setup;
    BoundaryStop stop = {.diagnostics = so_far, .read = read, .absent = absent};
    stop.includes = {setup.macros.p + setup.options.predef_incl,
                     setup.macros_size - setup.options.predef_incl};
    SourceInput &source = compile.job.source;
    boundary.names = {.source = source.path,
                      .output = source.outputs.main,
                      .depfile = source.outputs.depfile,
                      .depfile_targets = source.outputs.depfile_targets};
    boundary.reached(boundary.context, boundary, stop);

    if (boundary.exit)
        pp::diagnostics(compile.unit)->fatal_jump = boundary.exit;
    *definitions = stop.definitions;
    source.outputs.main = boundary.names.output;
    source.outputs.depfile = boundary.names.depfile;
    source.outputs.depfile_targets = boundary.names.depfile_targets;
    if (boundary.names.source == source.path)
        return;
    source.path = boundary.names.source;
    *path = source_name(compile.job, compile.storage);
    at.options.dbg_name = *path;
    pp::dependency_main_set(compile.unit, *path);
}

/* C, C++ or Rust to assembly, an object or the errors alone */
static void compile_code(Compile &compile)
{
    const CompileJob &job = compile.job;
    const bool makes_object = job.action == CompileAction::Object;
    int emit = 0;
    if (job.action == CompileAction::Assembly)
        emit = 1;
    else if (makes_object)
        emit = 2;
    cc::Options options =
        generator_options(job, compile.target, compile.setup,
                          compile.layer_outputs, emit, compile.storage);
    options.nthreads = static_cast<int>(compile.threads);
    if (compile.workspace) {
        options.as = compile.workspace->assembler;
        options.obj = compile.workspace->object;
    }
    if (compile.target.is_wasm()) {
        options.wasm_object = &compile.wasm_object;
        options.wasm_object_size = &compile.wasm_object_size;
    }

    if (makes_object && job.codegen.settings.at_link_time &&
        link_time_possible(job.target)) {
        link_job_write(job, compile.link_job);
        options.link_job = &compile.link_job;
        options.link_options = codegen_key(job);
    }

    if (compile.saved) {
        options.sections = 7; /* the link drops what nothing reaches */
        saved_unit_compile(compile, options);
    } else if (compile.is_rust()) {
        compile.messages.source_blame();
        const auto &asked = *std::get_if<RustOptions>(&job.source.language);
        if (asked.part != RustPart::Program)
            options.sections |= 3; /* a link drops what a program has not */
        rust::CompileOptions rust =
            rust_options(job, compile.target, compile.source,
                         compile.layer_outputs, compile.storage);
        common::Buffer macro_answers = {};
        if (asked.part == RustPart::OneCrate && makes_object)
            rust.macro_answers = &macro_answers;
        compile.failed = rust::compile(rust, compile.unit, &options) != 0;
        bytes_add(compile.result.macro_answers, macro_answers.p,
                  macro_answers.n);
        common::buffer_release(&macro_answers);
    } else {
        cplusplus::CompileOptions cxx =
            cxx_options(job, compile.setup, compile.source,
                        compile.layer_outputs, compile.storage);
        AtBoundary at = {.compile = compile, .options = options};
        if (HeaderBoundary *boundary = compile.boundary) {
            cxx.boundary = boundary_reached;
            cxx.boundary_context = &at;
            cxx.boundary_missed = &boundary->missed;
            cxx.units_ahead = !boundary->first_lines.empty();
            cxx.prefix_watch = boundary->watch;
        }
        compile.failed = cplusplus::compile(&cxx, compile.unit, &options) != 0;
        if (cxx.edition)
            pp::options_restore(compile.unit, &compile.setup.options);
    }
    if (compile.failed || pp::error_count(compile.unit) || !makes_object)
        return;
    if (compile.target.is_wasm()) {
        bytes_add(compile.main, compile.wasm_object, compile.wasm_object_size);
        compile.has_main = true;
    } else {
        object_make(compile);
    }
}

static void unit_run(Compile &compile)
{
    const CompileAction action = compile.job.action;
    if (tokens_inspected(compile.job.inspection.tokens)) {
        compile.failed = !tokens_inspect(
            compile.job.inspection.tokens, compile.job.place.directory,
            *compile.unit, compile.assembly.descriptor());
        return;
    }
    if (compile.is_rust() ||
        (!compile.is_assembler() && action >= CompileAction::Check))
        compile_code(compile);
    else if (compile.is_assembler() && action == CompileAction::Object)
        preprocess_and_assemble(compile);
    else if (action == CompileAction::Check ||
             action == CompileAction::Dependencies)
        unit_drain(compile.unit);
    else if (action == CompileAction::ModuleDependencies)
        modules_scan(compile);
    else
        preprocess(compile); /* (-S of a .S is its text) */
}

/* (also after an error that ended the unit) */
static void expected_compare(Compile &compile)
{
    pp::diagnostics_finish(compile.unit);
}

static void source_assemble(Compile &compile)
{
    assemble(compile, compile.source);
}

/* ---- the boundary ---- */

struct Stage {
    void (*run)(Compile &);
    Compile *compile;
};

static void stage_enter(void *context)
{
    const auto *stage = static_cast<const Stage *>(context);
    if (pp::Context *unit = stage->compile->unit)
        pp::fatal_jump_set(unit, common::job_context_get().exit);
    stage->run(*stage->compile);
}

static Ended guarded(void (*run)(Compile &), Compile &compile,
                     bool &shared_is_whole)
{
    Stage stage = {.run = run, .compile = &compile};
    const JobEnd end = job_guarded(
        stage_enter, &stage, compile.setup.options.main, compile.last_words);
    if (end.how == Ended::ByBug) {
        compile.workspace = nullptr; /* it may be in any state */
        if (end.held_lock)
            shared_is_whole = false;
    }
    return end.how;
}

/* ---- what was read ---- */

static uint64_t file_digest(Compile &compile, const char *path)
{
    if (compile.source.text &&
        path == std::string_view(source_name(compile.job, compile.storage)))
        return common::digest_xxh3(compile.source.text, compile.source.size);
    if (!compile.is_rust()) {
        /* the bytes that the unit had, which the lexer keeps, or reads
           again where it gave them back */
        const std::string_view name = path;
        List<char> padded;
        const std::string_view directory = compile.job.place.directory;
        if (!path_is_whole(path) && !directory.empty()) {
            padded.append_range(directory);
            padded.push_back('/');
        }
        padded.append_range(name);
        const size_t size = padded.size();
        padded.resize(size + 16);
        if (const lex::File *file = lex::file_get(padded.data(), size);
            file && lex::file_bytes_need(file))
            return common::digest_xxh3(file->src, file->size);
    }
    port::MappedFile mapping;
    port::FileStat information{};
    if (!port::file_map(
            path_in(compile.job.place.directory, path, compile.storage),
            &mapping, &information))
        return 0;
    return common::digest_xxh3(mapping.p, mapping.n);
}

static void dependencies_collect(Compile &compile)
{
    Dependencies &found = compile.result.dependencies;
    List<const char *> names;
    if (compile.unit) {
        pp::file_names(compile.unit, &names, 0);
        compile.result.time_used = pp::names_time_or_main(compile.unit);
    } else {
        names.push_back(source_name(compile.job, compile.storage));
    }
    for (const char *name : names)
        found.read.push_back({.path = found.storage.text_copy(name),
                              .digest = file_digest(compile, name)});
    common::Owned<common::unordered_set<common::StringKey>> met;
    for (const char *path : compile.setup.absent)
        if (met.insert(common::string_key(path,
                                          static_cast<uint32_t>(strlen(path))))
                .second)
            found.absent.push_back(found.storage.text_copy(path));
}

static void rule_append(const Compile &compile, common::Buffer &text)
{
    const OutputOptions &outputs = compile.job.source.outputs;
    List<const char *> names;
    if (compile.unit)
        pp::file_names(compile.unit, &names, !outputs.depfile_system_headers);
    common::VspanRange<const std::string_view> targets =
        outputs.depfile_targets;
    if (targets.empty())
        targets = {&outputs.main, &outputs.main + 1};
    depfile_append({.targets = targets,
                    .files = names,
                    .phony_targets = outputs.depfile_phony_targets},
                   text);
}

/* ---- the end ---- */

/* the messages of every layer */
static void messages_collect(Compile &compile)
{
    if (compile.unit && !compile.compares_expected())
        records_collect(*pp::diagnostics(compile.unit),
                        compile.result.diagnostics);
    compile.messages.give(compile.result.diagnostics);
    compile.last_words.give(compile.result.diagnostics);
}

static Status outputs_write(Compile &compile)
{
    const OutputOptions &outputs = compile.job.source.outputs;
    common::Buffer rule = {};
    if (compile.job.action == CompileAction::Dependencies ||
        !outputs.depfile.empty())
        rule_append(compile, rule);
    const void *rule_text = rule.p;
    const auto *rule_bytes = static_cast<const uint8_t *>(rule_text);
    if (compile.job.action == CompileAction::Dependencies) {
        bytes_add(compile.main, rule_bytes, rule.n);
        compile.has_main = true;
    }
    List<OutputFile> files;
    if (compile.has_main && !outputs.main.empty() &&
        compile.job.action != CompileAction::ModuleDependencies)
        files.push_back({.path = outputs.main, .contents = compile.main});
    else if (compile.has_main)
        compile.result.output = std::move(compile.main);
    if (!compile.module_file.empty())
        files.push_back(
            {.path = outputs.module_file, .contents = compile.module_file});
    if (!outputs.depfile.empty())
        files.push_back({.path = outputs.depfile,
                         .contents = {rule_bytes, rule_bytes + rule.n}});
    const Status status = output_files_write(compile.job.place.directory, files,
                                             compile.result.diagnostics);
    common::buffer_release(&rule);
    return status;
}

/* the layers that a precompiled header stands for */
static Status layers_read(Compile &compile)
{
    const PrecompiledHeader &header = compile.job.preprocessor.precompiled;
    if (header.path.empty() || header.replaced)
        return Status::Ok;
    Files files({.directory = compile.job.place.directory,
                 .given = compile.job.place.given_files});
    const Status status = precompiled_header_read(
        compile.job, files, compile.storage, compile.setup.layers,
        compile.result.diagnostics);
    /* the result depends on it, whether it fitted or not */
    Dependencies &found = compile.result.dependencies;
    for (const FileRead &file : files.dependencies().read)
        found.read.push_back({.path = found.storage.text_copy(file.path),
                              .digest = file.digest});
    for (const std::string_view path : files.dependencies().absent)
        found.absent.push_back(found.storage.text_copy(path));
    return status;
}

/* what the stages' end and the messages come to */
static Status status_of(const Compile &compile, Ended ended)
{
    if (ended == Ended::ByBug)
        return Status::InternalError;
    if (compile.compares_expected() && compile.setup.unexpected >= 0)
        return compile.setup.unexpected ? Status::Failed : Status::Ok;
    if (compile.failed || (compile.unit && pp::error_count(compile.unit)))
        return Status::Failed;
    /* (a limit, or no memory: no wrong program) */
    if (ended == Ended::ByFailure)
        return Status::SystemFailed;
    return compile.result.diagnostics.has_error() ? Status::Failed : Status::Ok;
}

static Status unit_finish(Compile &compile, Ended ended, const StopFlag *stop,
                          bool &shared_is_whole)
{
    messages_collect(compile);
    const bool is_read =
        !compile.result.listing.is_open() || compile.result.listing.map();
    Status status = status_of(compile, ended);
    if (status == Status::Ok && !is_read)
        status = refuse(compile.result.diagnostics, Status::SystemFailed,
                        "scratch-file",
                        {"cannot read a scratch file: ", strerror(errno)});
    /* (no memory, or a limit: the files say nothing of the result, and the
       lexer may have no room to read them) */
    if (status == Status::InternalError || status == Status::SystemFailed)
        return status;
    if ((!compile.is_last || compile.precompiles) && !compile.saved) {
        ended = guarded(dependencies_collect, compile, shared_is_whole);
        if (ended != Ended::ByReturn)
            return ended == Ended::ByBug ? Status::InternalError
                                         : Status::SystemFailed;
    }
    if (status == Status::Ok && stop_requested(stop))
        return Status::Cancelled;
    if (status == Status::Ok && makes_text(compile.job) && !compile.has_main) {
        compile.has_main = compile.assembly.read(compile.main);
        if (!compile.has_main)
            status = refuse(compile.result.diagnostics, Status::SystemFailed,
                            "scratch-file",
                            {"cannot read a scratch file: ", strerror(errno)});
    }
    if (status == Status::Ok && compile.precompiles) {
        precompiled_header_write(compile.job, compile.setup.layers,
                                 compile.result.dependencies.read,
                                 compile.storage, compile.main);
        compile.has_main = true;
    }
    if (status == Status::Ok)
        return outputs_write(compile);
    /* (a listing of what is wrong is worth having too) */
    if (status == Status::Failed && !compile.has_main &&
        compile.job.action == CompileAction::Check && makes_text(compile.job))
        compile.has_main = compile.assembly.read(compile.main);
    if (status == Status::Failed && compile.has_main &&
        (compile.job.action == CompileAction::Preprocess ||
         compile.job.action == CompileAction::Check) &&
        compile.job.source.outputs.main.empty())
        compile.result.output = std::move(compile.main);
    return status;
}

/* where the headers of vroom's C++ library are */
static std::string_view own_library_directory(const CompileJob &job)
{
    for (const IncludeDirectory &d : job.system_directories)
        if (d.path.ends_with("/cxx"))
            return d.path;
    return {};
}

/* whether what the header declares is there: it was read, or the files that it
   stands for */
static bool is_there(Compile &compile,
                     common::VspanRange<const char *const> read,
                     std::string_view header)
{
    for (const std::string_view file : read)
        if (is_file_of(file, header))
            return true;
    if (header.ends_with(".h"))
        return false; /* (the system's) */
    port::MappedFile mapping;
    port::FileStat information{};
    const std::string_view path = compile.storage.text_join(
        {own_library_directory(compile.job), "/", header});
    if (!port::file_map(compile.storage.text_copy(path).data(), &mapping,
                        &information))
        return true; /* (not one of ours yet: there is nothing to include) */
    const void *bytes = mapping.p;
    return is_read_by_parts({static_cast<const char *>(bytes), mapping.n},
                            read);
}

/* asks for the header, which `name` at that place needs, when it has one that
   was neither read nor asked for; one that was read came too late, if the name
   is what an error is about */
static void header_ask(Compile &compile,
                       common::VspanRange<const char *const> read,
                       std::string_view header, std::string_view name,
                       const SourceLocation &at, bool is_error)
{
    if (header.empty())
        return;
    const bool is_late = is_there(compile, read, header);
    if (is_late && !is_error)
        return;
    for (const ForgottenUse &f : *compile.forgotten)
        if (f.header == header)
            return;
    Storage &storage = *compile.forgotten_text;
    compile.forgotten->push_back({.header = header,
                                  .name = storage.text_copy(name),
                                  .at = {.path = storage.text_copy(at.path),
                                         .line = at.line,
                                         .column = at.column},
                                  .is_late = is_late});
}

/* what the unit that failed has of the library without its header: std::NAME
   in its files, and the names that the errors are about */
static void forgotten_collect(Compile &compile)
{
    List<const char *> all, own;
    pp::file_names(compile.unit, &all, 0);
    pp::file_names(compile.unit, &own, 1);
    List<ForgottenHeader> found;
    for (const char *name : own) {
        port::MappedFile mapping;
        port::FileStat information{};
        std::string_view text = {compile.source.text, compile.source.size};
        if (name !=
                std::string_view(source_name(compile.job, compile.storage)) ||
            !compile.source.text) {
            if (!port::file_map(
                    path_in(compile.job.place.directory, name, compile.storage),
                    &mapping, &information))
                continue;
            text = {
                static_cast<const char *>(static_cast<const void *>(mapping.p)),
                mapping.n};
        }
        found.clear();
        forgotten_headers_find(text, found);
        for (const ForgottenHeader &f : found) {
            const std::string_view before =
                std::string_view(text.data(), f.offset);
            const size_t line = before.rfind('\n') + 1; /* (npos + 1 is 0) */
            header_ask(compile, all, f.header, f.name,
                       {.path = name,
                        .line = static_cast<uint32_t>(
                            std::ranges::count(before, '\n') + 1),
                        .column = static_cast<uint32_t>(f.offset - line + 1)},
                       false);
        }
    }
    for (const Diagnostic &d : compile.result.diagnostics.all()) {
        if (d.severity < Severity::Error)
            continue;
        const std::string_view word =
            word_at(d.source_line.value_or(""), d.location.column - 1);
        header_ask(compile, all, standard_header_of(word), word, d.location,
                   true);
        /* (a template that is not declared is a syntax error behind its name) */
        found.clear();
        forgotten_headers_find(d.source_line.value_or(""), found);
        for (const ForgottenHeader &f : found)
            if (f.offset < d.location.column + 5) /* (at most std:: on) */
                header_ask(compile, all, f.header, f.name,
                           {.path = d.location.path,
                            .line = d.location.line,
                            .column = static_cast<uint32_t>(f.offset + 1)},
                           true);
        const size_t quote = d.message.find('\'');
        if (quote == std::string_view::npos)
            continue;
        const std::string_view quoted = word_at(d.message, quote + 1);
        header_ask(compile, all, standard_header_of(quoted), quoted, d.location,
                   true);
    }
}

static Status stages_run(Compile &compile, const StopFlag *stop,
                         bool &shared_is_whole)
{
    const CompileJob &job = compile.job;
    if (const Status status = supported(compile); status != Status::Ok)
        return status;
    if (compile.boundary && !stops_at_boundary(compile))
        return unimplemented(
            compile.result.diagnostics,
            "stopping this kind of compile behind its headers");
    if (const Status status = compile_target_find(
            job.target, job.codegen.settings.general_registers_only,
            compile.target, compile.result.diagnostics);
        status != Status::Ok)
        return status;
    const bool only_assembles =
        compile.is_assembler() && job.source.is_preprocessed;
    if (only_assembles && job.action != CompileAction::Object) {
        compile.result.diagnostics.add(
            {.severity = Severity::Warning,
             .id = "input-unused",
             .message = compile.storage.text_join(
                 {job.source.path, ": 'assembler' input unused"}),
             .group = "unused-command-line-argument"});
        return Status::Ok;
    }
    if (const Status status = source_read(compile); status != Status::Ok)
        return status;
    if ((makes_text(job) && !compile.assembly.open()) ||
        ((job.inspection != InspectionOptions{} ||
          job.preprocessor.includes_listed) &&
         !compile.result.listing.open()))
        return refuse(compile.result.diagnostics, Status::SystemFailed,
                      "scratch-file",
                      {"cannot make a scratch file: ", strerror(errno)});
    compile.layer_outputs.assembly = compile.assembly.descriptor();
    compile.layer_outputs.listing = compile.result.listing.descriptor();
    if (job.action == CompileAction::Object && !compile.target.is_wasm()) {
        const Ended made = guarded(workspace_set, compile, shared_is_whole);
        if (made != Ended::ByReturn)
            return unit_finish(compile, made, stop, shared_is_whole);
    }
    if (only_assembles)
        return unit_finish(compile,
                           guarded(source_assemble, compile, shared_is_whole),
                           stop, shared_is_whole);

    if (const Status status = layers_read(compile); status != Status::Ok)
        return status;
    if (compile.boundary)
        compile.setup.first_lines = compile.boundary->first_lines;
    preprocessor_setup(job, compile.target, compile.source,
                       compile.layer_outputs, compile.storage, compile.setup);
    if (compile.boundary) {
        /* the tokens end behind the -include files; the source is entered at
           the stop (pp::main_enter) */
        compile.setup.options.main_src = "";
        compile.setup.options.main_len = 0;
    }
    if (compile.replays_headers && job.action >= CompileAction::Check &&
        std::holds_alternative<COptions>(job.source.language))
        compile.setup.options.no_header_cache = 0;
    Ended ended = guarded(unit_open, compile, shared_is_whole);
    if (compile.unit) {
        if (stop_requested(stop)) {
            pp::pp_close(compile.unit);
            return Status::Cancelled;
        }
        if (!compile.failed)
            ended = guarded(unit_run, compile, shared_is_whole);
        if (ended == Ended::ByReturn && !compile.failed &&
            job.action >= CompileAction::Check && job.source.is_module_unit &&
            !job.source.outputs.module_file.empty() &&
            !pp::error_count(compile.unit))
            ended = guarded(module_file_make, compile, shared_is_whole);
        if (compile.compares_expected() && ended != Ended::ByBug)
            ended = guarded(expected_compare, compile, shared_is_whole);
    }
    const Status status = unit_finish(compile, ended, stop, shared_is_whole);
    if (status == Status::Failed && compile.forgotten && compile.unit)
        forgotten_collect(compile);
    if (compile.unit)
        compile.result.time_used = pp::names_time_or_main(compile.unit);
    if (compile.unit)
        pp::pp_close(compile.unit);
    return status;
}

/* ---- the headers that a unit forgot (forgotten-headers.h) ---- */

/* what -W says of the warning: none, a warning or an error */
static std::optional<Severity>
forgotten_severity(const DiagnosticOptions &asked)
{
    Severity severity = Severity::Warning;
    bool is_on = !asked.warnings_off;
    bool errors = false;
    for (const WarningChoice &choice : asked.warnings) {
        if (choice.group == "error" || choice.group.empty())
            errors = choice.state == diag::WarningState::Error;
        if (choice.group != "missing-include")
            continue;
        is_on = choice.state != diag::WarningState::Off;
        errors = choice.state == diag::WarningState::Error;
    }
    if (!is_on)
        return std::nullopt;
    if (errors)
        severity = Severity::Error;
    return severity;
}

/* the job with the headers in front of the source */
static CompileJob with_headers(const CompileJob &job,
                               common::VspanRange<const ForgottenUse> headers,
                               Storage &storage)
{
    /* (by their paths: a file of the program may have the same name) */
    const std::string_view directory = own_library_directory(job);
    List<MacroAction> actions;
    actions.append_range(job.preprocessor.actions);
    for (const ForgottenUse &h : headers)
        actions.push_back(
            {.kind = MacroActionKind::Include,
             .text = h.header.ends_with(".h") /* (the system's) */
                         ? h.header
                         : storage.text_join({directory, "/", h.header})});
    CompileJob again = job;
    again.preprocessor.actions = storage.array_copy<MacroAction>(actions);
    return again;
}

static CompileResult compile_once(const CompileJob &job, const CompileRun &how,
                                  bool &shared_is_whole,
                                  List<ForgottenUse> *forgotten, Storage &text)
{
    CompileResult result;
    Compile compile(job, result);
    compile.threads = std::max(how.threads, 1u);
    compile.replays_headers = how.replays_headers;
    compile.is_last = how.is_last;
    compile.saved = how.unit;
    compile.boundary = how.boundary;
    compile.forgotten = forgotten;
    compile.forgotten_text = &text;
    /* (the front end's word for it is the process's; only read where it is as
       it should be: other threads may compile then) */
    /* (it then gives the tokens' memory back early, which a module unit's
       second reading needs) */
    /* (with a stop, a process that is forked there is the one that ends, and
       says so itself) */
    const bool nothing_follows =
        how.is_last && !how.boundary &&
        !(job.source.is_module_unit && !job.source.outputs.module_file.empty());
    if (cplusplus::process_ends_after_job != nothing_follows)
        cplusplus::process_ends_after_job = nothing_follows;
    result.status = stages_run(compile, how.stop, shared_is_whole);
    if (HeaderBoundary *boundary = std::exchange(compile.boundary, nullptr)) {
        BoundaryStop stop = {.has_ended = true,
                             .diagnostics = result.diagnostics};
        boundary->reached(boundary->context, *boundary, stop);
    }
    return result;
}

CompileResult compile_run(const CompileJob &job, const CompileRun &how,
                          bool &shared_is_whole)
{
    if (CompileResult by_image; how.image && image_compile(job, how, by_image))
        return by_image;
    Storage text;
    List<ForgottenUse> forgotten;
    const bool asks = job.preprocessor.forgotten_headers_included &&
                      job.action >= CompileAction::Check && !how.boundary &&
                      !how.unit;
    CompileResult result = compile_once(job, how, shared_is_whole,
                                        asks ? &forgotten : nullptr, text);
    /* (the errors stop at a limit, and more names may be behind it) */
    for (size_t before = 0;
         result.status == Status::Failed && forgotten.size() != before;) {
        before = forgotten.size();
        /* (a process that ends after the job gave the files' text back; no
           other job is running then) */
        if (cplusplus::process_ends_after_job)
            lex::cache_flush();
        result = compile_once(with_headers(job, forgotten, text), how,
                              shared_is_whole, &forgotten, text);
    }
    const auto severity = forgotten_severity(job.diagnostics);
    if (!severity)
        return result;
    for (const ForgottenUse &f : forgotten) {
        if (f.is_late && result.status == Status::Failed)
            continue; /* (the order was not what is wrong) */
        result.diagnostics.add(
            {.severity = *severity,
             .id = "missing-include",
             .message =
                 text.text_join({"'", f.name, "' is declared in <", f.header,
                                 f.is_late ? ">, which is included after this"
                                           : ">, which is not included"}),
             .group = "missing-include",
             .raised_to_error = *severity == Severity::Error,
             .location = f.at});
    }
    if (!forgotten.empty() && *severity == Severity::Error &&
        result.status == Status::Ok)
        result.status = Status::Failed;
    return result;
}

} // namespace vroom
