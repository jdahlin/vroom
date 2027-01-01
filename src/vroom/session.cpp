/* session.cpp: the session and its jobs (vroom/session.h). */
#include "vroom/session.h"

#include <atomic>
#include <optional>
#include <utility>

#include "compile.h"
#include "frontend/lex/lex.h"
#include "archive.h"
#include "library-share.h"
#include "link.h"
#include "path.h"
#include "vroom/executor.h"
#include "vroom/kept.h"
#include "vroom/serialize.h"

namespace vroom
{

/* (what jobs share is the process's, so this is too) */
static std::atomic<bool> shared_is_whole = true;

bool Session::usable()
{
    return shared_is_whole;
}

/* why no job may start now; Ok: it may */
static Status refused(const StopFlag *stop)
{
    if (!Session::usable())
        return Status::InternalError;
    return stop_requested(stop) ? Status::Cancelled : Status::Ok;
}

void Session::files_changed(
    common::VspanRange<const std::string_view> /*paths*/)
{
    /* (whichever: finding one again is cheap for one build) */
    const port::Lock lock(toolchain_mutex);
    toolchain_of.clear();
    lex::cache_epoch_advance();
}

CompileResult Session::compile(const CompileJob &job, const StopFlag *stop)
{
    return compile_as(job, stop, false);
}

/* `is_last`: the process compiles nothing beside it or after it */
CompileResult Session::compile_as(const CompileJob &job, const StopFlag *stop,
                                  bool is_last)
{
    CompileResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
    bool is_whole = true;
    result = compile_run(job,
                         {.stop = stop,
                          .threads = options.job_threads,
                          .replays_headers = options.replays_headers,
                          .is_last = is_last,
                          .boundary = options.boundary},
                         is_whole);
    if (!is_whole)
        shared_is_whole = false;
    return result;
}

LinkResult Session::link(const LinkJob &job,
                         common::VspanRange<const LinkObject> objects,
                         const StopFlag *stop)
{
    LinkResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
    for (uint32_t i = 0; i < job.inputs.size(); i++) {
        if (!std::holds_alternative<CompiledInput>(job.inputs[i]) ||
            (i < objects.size() && objects[i]))
            continue;
        result.diagnostics.add({.severity = Severity::Error,
                                .id = "link-object",
                                .message = "an object is missing"});
        result.status = Status::Failed;
        return result;
    }
    bool is_whole = true;
    result = link_run(job, objects, options.job_threads, is_whole);
    if (!is_whole)
        shared_is_whole = false;
    return result;
}

ArchiveResult Session::archive(const ArchiveJob &job, const StopFlag *stop)
{
    ArchiveResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
    return archive_run(job, stop);
}

/* a path of the request that means another file in another directory */
static bool is_relative(std::string_view path)
{
    return !path.empty() && !path_is_whole(path);
}

/* null: there is none, and `status` and `diagnostics` say why */
const Toolchain *Session::toolchain_share(const Invocation &invocation,
                                          Status &status,
                                          Diagnostics &diagnostics)
{
    const ToolchainRequest &request = invocation.toolchain;
    bool in_directory = is_relative(request.sysroot) ||
                        is_relative(request.resource_directory) ||
                        is_relative(request.cxx_directory) ||
                        is_relative(request.cxx_runtime) ||
                        is_relative(request.gcc_directory) ||
                        is_relative(request.gcc_root);
    for (const std::string_view prefix : request.prefixes)
        in_directory = in_directory || is_relative(prefix);
    const uint64_t key = toolchain_key(
        request, in_directory ? invocation.directory : std::string_view());
    /* held while it is looked for: others would look for the same one */
    const port::Lock lock(toolchain_mutex);
    const auto before = toolchain_of.find(key);
    if (before != toolchain_of.end()) {
        status = Status::Ok;
        return before->second;
    }
    FileSource source = options.system;
    if (source.directory.empty())
        source.directory = invocation.directory;
    Files files(source);
    Result<Toolchain> found = toolchain_find(request, files);
    status = found.status;
    diagnostics = std::move(found.diagnostics);
    if (status != Status::Ok)
        return nullptr;
    const Toolchain *toolchain = &toolchains.add(std::move(found.value));
    toolchain_of.insert_or_assign(key, toolchain);
    return toolchain;
}

Result<PreparedCommand> Session::prepare(Invocation invocation)
{
    Result<PreparedCommand> result;
    const Toolchain *toolchain =
        toolchain_share(invocation, result.status, result.diagnostics);
    if (!toolchain)
        return result;
    Result<Plan> planned = plan_make(invocation, *toolchain);
    result.status = planned.status;
    for (const Diagnostic &diagnostic : planned.diagnostics.all())
        result.diagnostics.add(diagnostic);
    if (result.status != Status::Ok)
        return result;
    invocation.inputs.shrink_to_fit();
    result.value = {.invocation = std::move(invocation),
                    .toolchain = toolchain,
                    .plan = std::move(planned.value)};
    return result;
}

/* what a process of its own made, as if it had been made here */
static void shared_take(const CompileJob &job, const Reporter &reporter,
                        SharedCompile &made, CompileResult &result)
{
    result.status = *made.status;
    if (!made.messages.map() ||
        !port::file_write_all(2, made.messages.data(), made.messages.size()) ||
        (made.object.is_open() && !made.object.read(result.output)))
        result.status = Status::SystemFailed;
    if (*made.status == Status::InternalError && !made.messages.size()) {
        result.diagnostics.add(
            {.severity = Severity::Error,
             .id = "library-share",
             .message = "the process that compiled the source has ended"});
        if (reporter.compiled)
            reporter.compiled(reporter.context, job, result);
    }
}

/* the compiles at once, each reported when those before it are */
static Status compiles_run(Session &session,
                           common::VspanRange<const CompileJob> jobs,
                           const Reporter &reporter, const StopFlag *stop,
                           Kept<SharedCompile> &shared,
                           Kept<CompileResult> &results)
{
    Executor executor(session);
    List<bool> has_ended;
    for (const CompileJob &job : jobs) {
        const uint32_t which = results.size();
        const bool is_done = shared[which].status.has_value();
        if (!is_done)
            executor.submit(which, job, stop);
        results.add(CompileResult());
        has_ended.push_back(is_done);
    }
    Status status = Status::Ok;
    uint32_t next = 0; /* to report */
    for (;;) {
        for (; next < has_ended.size() && has_ended[next]; next++) {
            if (shared[next].status)
                shared_take(jobs.begin()[next], reporter, shared[next],
                            results[next]);
            else if (reporter.compiled)
                reporter.compiled(reporter.context, jobs.begin()[next],
                                  results[next]);
            if (status == Status::Ok)
                status = results[next].status;
        }
        std::optional<Completion> ended = executor.wait_one();
        if (!ended)
            return status;
        const auto which = static_cast<uint32_t>(ended->id);
        results[which] = std::move(ended->result);
        has_ended[which] = true;
    }
}

Status Session::run(const PreparedCommand &command, const Reporter &reporter,
                    const StopFlag *stop)
{
    const Plan &plan = command.plan;
    Kept<CompileResult> results; /* the link reads their bytes */
    Status status = Status::Ok;
    if (plan.compiles.size() == 1) {
        /* (on this thread: a pool would cost a small compile more) */
        const CompileJob &job = plan.compiles[0];
        const CompileResult &result =
            results.add(compile_as(job, stop, options.one_command));
        if (reporter.compiled)
            reporter.compiled(reporter.context, job, result);
        status = result.status;
    } else {
        Kept<SharedCompile> shared;
        for (uint32_t i = 0; i < plan.compiles.size(); i++)
            shared.add(SharedCompile());
        if (options.one_command && options.shares_library)
            library_share(plan.compiles, reporter, options.is_sharing_told,
                          shared);
        status =
            compiles_run(*this, plan.compiles, reporter, stop, shared, results);
    }
    if (!plan.link || status != Status::Ok)
        return status;
    List<LinkObject> objects;
    for (const PlannedLinkInput &input : plan.link->inputs) {
        LinkObject object;
        if (const auto *compiled = std::get_if<CompiledInput>(&input))
            object = {.name = plan.compiles[compiled->compile].source.path,
                      .contents = results[compiled->compile].output};
        objects.push_back(object);
    }
    const LinkResult result = link(*plan.link, objects, stop);
    if (reporter.linked)
        reporter.linked(reporter.context, *plan.link, result);
    return result.status;
}

} // namespace vroom
