/* library-share.cpp: the sources of a command share the library
   (library-share.h) */
#include "library-share.h"

#include <stdio.h>

#include "compile.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/owned.h"
#include "library-headers.h"
#include "port/fork.h"
#include "port/job-regions.h"
#include "port/task.h"
#include "vroom/serialize.h"
#include "vroom/unit-watch.h"

namespace vroom
{

namespace
{

/* the job without its source, which the library's headers are added to, and the
   lines that are read in front of the source */
struct LibraryJob {
    CompileJob job;
    std::string_view library; /* the directory */
    std::string_view first_lines;
};

/* null, or what does not share the library */
const char *library_job_make(const CompileJob &job, Storage &storage,
                             LibraryJob &made)
{
    const auto *language = std::get_if<CxxOptions>(&job.source.language);
    if (!language || job.source.is_module_unit || job.source.is_header ||
        job.source.is_preprocessed || job.source.path == "-" ||
        !job.place.given_files.empty())
        return "this kind of source";
    if (job.action != CompileAction::Object)
        return "an output other than an object";
    /* (the line table's files are in the order that they are read) */
    if (job.codegen.settings.debug.level != DebugInfo::None)
        return "debug information";
    if (!job.preprocessor.precompiled.path.empty())
        return "a precompiled header";
    std::string_view library;
    for (const IncludeDirectory &d : job.system_directories)
        if (d.path.ends_with("/cxx"))
            library = d.path;
    if (library.empty())
        return "another library";

    List<MacroAction> actions;
    common::OwnedBuffer lines;
    for (const MacroAction &action : job.preprocessor.actions) {
        if (action.kind == MacroActionKind::Include)
            common::buffer_format_append(lines.get(), "#include \"%.*s\"\n",
                                         static_cast<int>(action.text.size()),
                                         action.text.data());
        else if (action.kind != MacroActionKind::Define &&
                 action.kind != MacroActionKind::Undefine)
            return "-imacros";
        else if (lines->n)
            return "a macro behind an -include";
        else
            actions.push_back(action);
    }
    made.library = library;
    made.job = job;
    made.job.source.path = {};
    made.job.source.outputs = {};
    made.job.preprocessor.actions = storage.array_copy<MacroAction>(actions);
    made.first_lines = storage.text_copy({lines.data(), lines->n});
    return nullptr;
}

struct SharedEnd {
    bool is_told = false; /* its messages are written, and the status is its */
    Status status = Status::Ok;
};

/* of the process that has the library, and of those it goes on as */
struct Sharing {
    common::VspanRange<const CompileJob> jobs;
    const List<uint32_t> &which; /* of the jobs, those that share */
    Kept<SharedCompile> &compiles;
    std::string_view first_lines;
    const Reporter &reporter;
    SharedEnd *ends;           /* which every process sees */
    uint32_t job = UINT32_MAX; /* this process's */
};
Sharing *sharing;

/* the result of a job, for the first process */
void result_keep(uint32_t i, const CompileResult &result)
{
    Sharing &s = *sharing;
    SharedCompile &kept = s.compiles[i];
    if (!port::forked_error_to(kept.messages.descriptor()))
        return;
    if (kept.object.is_open() &&
        !port::file_write_all(kept.object.descriptor(), result.output.data(),
                              result.output.size()))
        return;
    if (s.reporter.compiled)
        s.reporter.compiled(s.reporter.context, s.jobs.begin()[i], result);
    s.ends[i] = {.is_told = true, .status = result.status};
}

/* An error, and no compile by itself instead: that would hide that the source
   takes twice as long, and that the library or the compiler is to be changed */
void refuse_job(uint32_t i, std::string_view why, std::string_view what)
{
    Storage text;
    CompileResult result;
    result.status = Status::Failed;
    result.diagnostics.add(
        {.severity = Severity::Error,
         .id = "library-share",
         .message = text.text_join(
             {"'", sharing->jobs.begin()[i].source.path,
              "' cannot share the analysis of the C++ library with the other "
              "sources: ",
              why, what.empty() ? "" : " ", what,
              " (-fno-share-library compiles each by itself)"})});
    result_keep(i, result);
}

[[noreturn]] void unit_missed(const char *why, const char *what)
{
    refuse_job(sharing->job, why, what);
    port::forked_end();
}

/* HeaderBoundary::reached.  Returns in the process of a source alone */
void at_boundary(void * /*context*/, HeaderBoundary &boundary,
                 BoundaryStop &stop)
{
    Sharing &s = *sharing;
    if (stop.has_ended || boundary.missed || !stop.diagnostics.all().empty()) {
        common::OwnedBuffer message;
        for (const Diagnostic &d : stop.diagnostics.all())
            common::buffer_append(message.get(), d.message.data(),
                                  d.message.size());
        for (const uint32_t i : s.which)
            refuse_job(i,
                       stop.diagnostics.all().empty()
                           ? "its headers are not analysed by themselves"
                           : "its headers have a message:",
                       {message.data(), message->n});
        port::forked_end();
    }
    cc::tables_ready(); /* (what each would do again) */
    int running = 0;
    for (const uint32_t i : s.which) {
        if (running == port::task_budget() && port::forked_wait())
            running--;
        const int made = port::process_fork();
        if (made < 0)
            break;
        if (made > 0) {
            running++;
            continue;
        }
        s.job = i;
        /* (freeing what the library took would copy its pages) */
        cplusplus::process_ends_after_job = true;
        port::process_shares_job = true;
        const CompileJob &job = s.jobs.begin()[i];
        boundary.names = {.source = job.source.path,
                          .output = job.source.outputs.main,
                          .depfile = job.source.outputs.depfile,
                          .depfile_targets =
                              job.source.outputs.depfile_targets};
        if (!s.first_lines.empty())
            stop.definitions = s.first_lines.data();
        return;
    }
    while (port::forked_wait()) {
    }
    port::forked_end();
}

} // namespace

void library_share(common::VspanRange<const CompileJob> jobs,
                   const Reporter &reporter, bool is_told,
                   Kept<SharedCompile> &compiles)
{
    Storage storage;
    LibraryJob library;
    uint64_t key = 0;
    List<uint32_t> which;
    for (uint32_t i = 0; i < jobs.size(); i++) {
        const CompileJob &job = jobs.begin()[i];
        LibraryJob its;
        if (const char *why = library_job_make(job, storage, its)) {
            if (is_told)
                (void)fprintf(stderr, "library: not shared by %.*s: %s\n",
                              static_cast<int>(job.source.path.size()),
                              job.source.path.data(), why);
            continue;
        }
        const uint64_t its_key = compile_job_key(its.job, its.first_lines);
        if (which.empty()) {
            library = its;
            key = its_key;
        } else if (its_key != key) {
            continue; /* (a command has one set of options for a language) */
        }
        which.push_back(i);
    }
    if (which.size() < 2 || !port::fork_possible())
        return;
    List<std::string_view> headers;
    library_headers_find(jobs, which, library.library, storage, headers);
    if (is_told)
        (void)fprintf(stderr, "library: %u headers for %u sources\n",
                      static_cast<unsigned>(headers.size()),
                      static_cast<unsigned>(which.size()));
    if (headers.empty())
        return;
    /* (by their names, from a file: each is then the system header that it is
       to a source) */
    common::OwnedBuffer lines;
    for (const std::string_view header : headers)
        common::buffer_format_append(lines.get(), "#include <%.*s>\n",
                                     static_cast<int>(header.size()),
                                     header.data());
    ScratchFile includes;
    if (!includes.open() ||
        !port::file_write_all(includes.descriptor(), lines.data(), lines->n))
        return;
    List<MacroAction> actions;
    actions.append_range(library.job.preprocessor.actions);
    actions.push_back(
        {.kind = MacroActionKind::Include, .text = includes.name()});
    library.job.preprocessor.actions = storage.array_copy<MacroAction>(actions);
    library.job.source.path = jobs.begin()[which[0]].source.path;
    auto *ends = static_cast<SharedEnd *>(
        port::forked_memory(jobs.size() * sizeof(SharedEnd)));
    if (!ends)
        return;
    for (const uint32_t i : which)
        if (!compiles[i].messages.open() ||
            (jobs.begin()[i].source.outputs.main.empty() &&
             !compiles[i].object.open()))
            return;
    Sharing here = {.jobs = jobs,
                    .which = which,
                    .compiles = compiles,
                    .first_lines = library.first_lines,
                    .reporter = reporter,
                    .ends = ends};
    sharing = &here;
    /* (a process of its own: this one has the others' sources to compile) */
    const int made = port::process_fork();
    if (made < 0)
        return;
    if (made == 0) {
        HeaderBoundary boundary = {
            .reached = at_boundary,
            .watch = unit_watch(unit_missed, library.library)};
        bool is_whole = true;
        const CompileResult result =
            compile_run(library.job, {.boundary = &boundary}, is_whole);
        if (boundary.missed)
            refuse_job(here.job, "it changes what the library declares", "");
        else
            result_keep(here.job, result);
        port::forked_end();
    }
    while (port::forked_wait()) {
    }
    for (const uint32_t i : which)
        compiles[i].status =
            ends[i].is_told ? ends[i].status : Status::InternalError;
}

} // namespace vroom
