/*
 * compile.cpp: the stages of a compile (compile.h).
 *
 *   source_read -> unit_open -> preprocess | compile_code -> assemble
 *     -> object_make -> dependencies -> outputs
 *
 * The layers end a job that cannot go on by a jump (common/fail.h), which runs
 * no destructor: guarded() is the one place it lands.  All that a stage has to
 * give back is in Compile, which is outside of it.
 */
#include "compile.h"

#include <array>
#include <errno.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#include "arch/wasm/as/wasmas.h"
#include "arch/wasm/features.h"
#include "as/as.h"
#include "codegen/emit.h"
#include "common/buffer.h"
#include "common/digest.h"
#include "common/fail.h"
#include "common/hash-table.h"
#include "compile-options.h"
#include "compile-target.h"
#include "depfile.h"
#include "diagnostic-collect.h"
#include "obj/obj.h"
#include "output-files.h"
#include "port/file.h"
#include "port/path.h"
#include "port/sync.h"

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
    const port::Lock lock(workspace_mutex);
    workspace->next = workspaces_free;
    workspaces_free = workspace;
}

/* ---- a compile's state ---- */

/* a file that a layer writes text to, read back when it is done */
class ScratchFile
{
  public:
    ScratchFile() = default;
    ScratchFile(const ScratchFile &) = delete;
    ScratchFile &operator=(const ScratchFile &) = delete;
    ~ScratchFile()
    {
        if (handle >= 0)
            port::file_temporary_close(handle, path.data());
    }
    bool open()
    {
        handle = port::file_temporary("vroom", path.data(), path.size());
        return handle >= 0;
    }
    int descriptor() const
    {
        return handle;
    }
    /* false: errno says why */
    bool read(List<uint8_t> &to) const
    {
        port::MappedFile mapping;
        port::FileStat information{};
        if (!port::file_map_fd(handle, &mapping, &information))
            return false;
        to.append_range(common::VspanRange<const uint8_t>(
            mapping.p, mapping.p + mapping.n));
        return true;
    }

  private:
    int handle = -1;
    std::array<char, 4096> path{};
};

namespace
{
struct Compile {
    Compile(const CompileJob &its_job, CompileResult &its_result)
        : job(its_job), result(its_result)
    {
    }
    Compile(const Compile &) = delete;
    Compile &operator=(const Compile &) = delete;
    ~Compile()
    {
        free(wasm_object);
        free(translated);
        free(macros);
        if (workspace)
            workspace_give(workspace);
    }

    const CompileJob &job;
    CompileResult &result;
    CompileTarget target;
    Storage storage;

    ScratchFile messages, output, listing;
    ScratchFiles scratch;
    port::MappedFile source_mapped;
    List<char> source_text; /* padded, when it is read here */
    SourceText source;
    PreprocessorSetup setup;

    pp::Context *unit = nullptr;
    Workspace *workspace = nullptr;
    /* from malloc */
    uint8_t *wasm_object = nullptr;
    size_t wasm_object_size = 0;
    char *translated = nullptr;
    char *macros = nullptr;

    /* the main output: these bytes, or what `output` has */
    List<uint8_t> main;
    bool has_main = false;
    bool failed = false; /* by the front end's own word */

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

static Status refuse(Compile &compile, Status status, std::string_view id,
                     std::initializer_list<std::string_view> message)
{
    Storage text;
    compile.result.diagnostics.add({.severity = Severity::Error,
                                    .id = id,
                                    .message = text.text_join(message)});
    return status;
}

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
    if (job.source.is_header && job.action >= CompileAction::Assembly)
        missing = "precompiling a header";
    if (!job.preprocessor.precompiled.path.empty())
        missing = "reading a precompiled header";
    for (const GivenFile &file : job.place.given_files)
        if (file.path != job.source.path)
            missing = "compiling with the contents of an included file given";
    if (job.preprocessor.shown_prefixes.size() > 1)
        missing = "showing more than one path prefix as another";
    const TokenInspection &tokens = job.inspection.tokens;
    if (!tokens.compared.empty() || tokens.hashed || tokens.counted)
        missing = "comparing, hashing and counting tokens";
    if (compile.is_rust() && job.action == CompileAction::Preprocess)
        missing = "preprocessing Rust";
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

/* `path` as the host's calls take it */
static const char *disk_path(Compile &compile, std::string_view path)
{
    const std::string_view whole = compile.storage.text_copy(path);
    const std::string_view directory = compile.job.place.directory;
    if (directory.empty() || port::path_is_absolute(whole.data()))
        return whole.data();
    return compile.storage.text_join({directory, "/", whole}).data();
}

/* the assembler reads a .s itself, and reads ahead of its end */
static constexpr size_t source_padding = 64;

static Status source_read(Compile &compile)
{
    const SourceInput &source = compile.job.source;
    for (const GivenFile &file : compile.job.place.given_files)
        compile.source = {.text =
                              file.content.data() ? file.content.data() : "",
                          .size = file.content.size()};
    const bool is_whole = compile.is_assembler() && source.is_preprocessed;
    if (compile.source.text) {
        if (!is_whole)
            return Status::Ok;
        compile.source_text.append_range(
            std::string_view(compile.source.text, compile.source.size));
    } else {
        if (source.path == "-")
            return refuse(compile, Status::Failed, "source-unreadable",
                          {"the text of standard input was not given"});
        const char *path = disk_path(compile, source.path);
        port::FileStat information{};
        const bool is_there = !port::path_stat(path, &information);
        /* (a missing one too: the message is made here) */
        const bool is_regular =
            is_there && port::mode_is_regular(information.st_mode);
        if (is_regular && !is_whole)
            return Status::Ok;
        if (!is_there || port::mode_is_directory(information.st_mode) ||
            !stream_read(path, compile.source_text)) {
            const char *reason = is_there ? strerror(EISDIR) : strerror(ENOENT);
            if (is_there && !port::mode_is_directory(information.st_mode))
                reason = strerror(errno);
            return refuse(compile, Status::SystemFailed, "source-unreadable",
                          {"cannot read '", source.path, "': ", reason});
        }
    }
    const size_t size = compile.source_text.size();
    compile.source_text.resize(size + source_padding);
    compile.source = {.text = compile.source_text.data(), .size = size};
    return Status::Ok;
}

/* ---- the stages behind the boundary ---- */

static void unit_open(Compile &compile)
{
    compile.unit = pp::pp_open(&compile.setup.options);
    compile.failed = !compile.unit;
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
        refuse(compile, Status::Failed, "assembler",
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
    const char *debug_directory = nullptr;
    if (debug.level != DebugInfo::None)
        debug_directory = debug.directory.empty()
                              ? directory
                              : storage.text_copy(debug.directory).data();
    as::debug_directory_set(assembler, debug_directory);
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
    if (as::run(assembler, object, text.text, text.size,
                source_name(job, storage), &message)) {
        compile.failed = true;
        text_collect(storage.text_join({"error: ", message}),
                     compile.result.diagnostics);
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
        generator_options(job, compile.target, compile.setup, compile.scratch,
                          emit, compile.storage);
    if (compile.workspace) {
        options.as = compile.workspace->assembler;
        options.obj = compile.workspace->object;
    }
    if (compile.target.is_wasm()) {
        options.wasm_object = &compile.wasm_object;
        options.wasm_object_size = &compile.wasm_object_size;
    }

    if (compile.is_rust()) {
        const rust::CompileOptions rust =
            rust_options(job, compile.target, compile.source, compile.scratch,
                         compile.storage);
        compile.failed = rust::compile(rust, compile.unit, &options) != 0;
    } else if (compile.setup.options.cxx) {
        const CplusplusCompileOptions cxx =
            cxx_options(job, compile.setup, compile.source, compile.scratch,
                        compile.storage);
        compile.failed =
            cplusplus::compile_pipeline(&cxx, compile.unit, &options) != 0;
        pp::options_restore(compile.unit, &compile.setup.options);
    } else {
        compile.failed = cc::translation_unit_run(compile.unit, &options,
                                                  codegen_unit_emit) != 0;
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
    if (compile.is_rust() ||
        (!compile.is_assembler() && action >= CompileAction::Check))
        compile_code(compile);
    else if (compile.is_assembler() && action == CompileAction::Object)
        preprocess_and_assemble(compile);
    else if (action == CompileAction::Check ||
             action == CompileAction::Dependencies)
        unit_drain(compile.unit);
    else
        preprocess(compile); /* (-S of a .S is its text) */
}

static void source_assemble(Compile &compile)
{
    assemble(compile, compile.source);
}

/* ---- the boundary ---- */

enum class Ended : uint8_t { ByReturn, ByFailure, ByBug };

/* `stage` with a place for the layers to jump to.  (No object with a
   destructor may live here: a jump runs none) */
static Ended guarded(void (*stage)(Compile &), Compile &compile,
                     bool &shared_is_whole)
{
    jmp_buf exit;
    const common::JobContext before = common::job_context_get();
    const int held = port::mutexes_held();
    if (setjmp(exit)) {
        const bool held_more = port::mutexes_held() > held;
        port::mutexes_release(held);
        common::job_context_set(before);
        if (common::job_failure_status() != common::internal_error_status)
            return Ended::ByFailure;
        if (held_more)
            shared_is_whole = false;
        /* it may be in any state */
        compile.workspace = nullptr;
        return Ended::ByBug;
    }
    common::job_context_set({.exit = &exit,
                             .fail_fd = compile.scratch.messages,
                             .name = compile.setup.options.main,
                             .fail_echoes = false});
    if (compile.unit)
        pp::fatal_jump_set(compile.unit, &exit);
    stage(compile);
    common::job_context_set(before);
    /* (a part that ran on another thread, or was tried) */
    if (common::job_internal_error) {
        common::job_failure_status();
        compile.workspace = nullptr;
        return Ended::ByBug;
    }
    return Ended::ByReturn;
}

/* ---- what was read ---- */

static uint64_t file_digest(Compile &compile, const char *path)
{
    if (compile.source.text &&
        path == std::string_view(source_name(compile.job, compile.storage)))
        return common::digest_xxh3(compile.source.text, compile.source.size);
    if (!compile.is_rust()) {
        /* the bytes that the unit had, which the lexer keeps */
        const std::string_view name = path;
        List<char> padded;
        const std::string_view directory = compile.job.place.directory;
        if (!port::path_is_absolute(path) && !directory.empty()) {
            padded.append_range(directory);
            padded.push_back('/');
        }
        padded.append_range(name);
        const size_t size = padded.size();
        padded.resize(size + 16);
        if (const lex::File *file = lex::file_get(padded.data(), size);
            file && !file->text_lost)
            return common::digest_xxh3(file->src, file->size);
    }
    port::MappedFile mapping;
    port::FileStat information{};
    if (!port::file_map(disk_path(compile, path), &mapping, &information))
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

static std::string_view text_of(const List<uint8_t> &bytes)
{
    const void *text = bytes.data();
    return {static_cast<const char *>(text), bytes.size()};
}

/* the messages of every layer; false: the scratch files cannot be read */
static bool messages_collect(Compile &compile)
{
    if (compile.unit)
        records_collect(*pp::diagnostics(compile.unit),
                        compile.result.diagnostics);
    List<uint8_t> text;
    const bool is_read = compile.messages.read(text) &&
                         compile.listing.read(compile.result.listing);
    text_collect(text_of(text), compile.result.diagnostics);
    return is_read;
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
    if (compile.has_main && !outputs.main.empty())
        files.push_back({.path = outputs.main, .contents = compile.main});
    else if (compile.has_main)
        compile.result.output = std::move(compile.main);
    if (!outputs.depfile.empty())
        files.push_back({.path = outputs.depfile,
                         .contents = {rule_bytes, rule_bytes + rule.n}});
    const Status status = output_files_write(compile.job.place.directory, files,
                                             compile.result.diagnostics);
    common::buffer_release(&rule);
    return status;
}

/* what the stages' end and the messages come to */
static Status status_of(const Compile &compile, Ended ended)
{
    if (ended == Ended::ByBug)
        return Status::InternalError;
    if (compile.failed || (compile.unit && pp::error_count(compile.unit)))
        return Status::Failed;
    /* (a limit, or no memory: no wrong program) */
    if (ended == Ended::ByFailure)
        return Status::SystemFailed;
    return compile.result.diagnostics.has_error() ? Status::Failed : Status::Ok;
}

static Status unit_finish(Compile &compile, Ended ended, const StopFlag *stop)
{
    const bool is_read = messages_collect(compile);
    Status status = status_of(compile, ended);
    if (status == Status::Ok && !is_read)
        status = refuse(compile, Status::SystemFailed, "scratch-file",
                        {"cannot read a scratch file: ", strerror(errno)});
    if (status == Status::InternalError)
        return status;
    dependencies_collect(compile);
    if (status == Status::Ok && stop_requested(stop))
        return Status::Cancelled;
    if (status == Status::Ok && compile.job.action == CompileAction::Assembly &&
        !compile.has_main) {
        compile.has_main = compile.output.read(compile.main);
        if (!compile.has_main)
            status = refuse(compile, Status::SystemFailed, "scratch-file",
                            {"cannot read a scratch file: ", strerror(errno)});
    }
    if (status == Status::Ok)
        return outputs_write(compile);
    if (status == Status::Failed && compile.has_main &&
        compile.job.action == CompileAction::Preprocess &&
        compile.job.source.outputs.main.empty())
        compile.result.output = std::move(compile.main);
    return status;
}

static Status stages_run(Compile &compile, const StopFlag *stop,
                         bool &shared_is_whole)
{
    const CompileJob &job = compile.job;
    if (const Status status = supported(compile); status != Status::Ok)
        return status;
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
    if (!compile.messages.open() || !compile.output.open() ||
        !compile.listing.open())
        return refuse(compile, Status::SystemFailed, "scratch-file",
                      {"cannot make a scratch file: ", strerror(errno)});
    compile.scratch = {.messages = compile.messages.descriptor(),
                       .output = compile.output.descriptor(),
                       .listing = compile.listing.descriptor()};
    if (job.action == CompileAction::Object && !compile.target.is_wasm())
        compile.workspace = workspace_take();
    if (only_assembles)
        return unit_finish(
            compile, guarded(source_assemble, compile, shared_is_whole), stop);

    preprocessor_setup(job, compile.target, compile.source, compile.scratch,
                       compile.storage, compile.setup);
    Ended ended = guarded(unit_open, compile, shared_is_whole);
    if (compile.unit) {
        if (stop_requested(stop)) {
            pp::pp_close(compile.unit);
            return Status::Cancelled;
        }
        ended = guarded(unit_run, compile, shared_is_whole);
    }
    const Status status = unit_finish(compile, ended, stop);
    if (compile.unit)
        pp::pp_close(compile.unit);
    return status;
}

CompileResult compile_run(const CompileJob &job, const StopFlag *stop,
                          bool &shared_is_whole)
{
    CompileResult result;
    Compile compile(job, result);
    result.status = stages_run(compile, stop, shared_is_whole);
    return result;
}

} // namespace vroom
