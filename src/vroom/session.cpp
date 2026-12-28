/*
 * session.cpp: the session and its jobs (vroom/session.h).
 * run() is written; the jobs it runs are stubs.
 */
#include "vroom/session.h"

#include <utility>

#include "vroom/kept.h"
#include "vroom/prefix.h"
#include "vroom/serialize.h"

namespace vroom
{

/* why no job may start now; Ok: it may */
Status Session::refused(const StopFlag *stop) const
{
    if (!usable())
        return Status::InternalError;
    return stop_requested(stop) ? Status::Cancelled : Status::Ok;
}

void Session::files_changed(
    common::VspanRange<const std::string_view> /*paths*/)
{
    /* (whichever: finding one again is cheap for one build) */
    const port::Lock lock(toolchain_mutex);
    toolchain_of.clear();
}

CompileResult Session::compile(const CompileJob & /*job*/, const StopFlag *stop)
{
    CompileResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
    result.status = unimplemented(result.diagnostics, "compiling");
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
    result.status = unimplemented(result.diagnostics, "linking");
    return result;
}

ArchiveResult Session::archive(const ArchiveJob & /*job*/, const StopFlag *stop)
{
    ArchiveResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
    result.status = unimplemented(result.diagnostics, "archiving");
    return result;
}

/* What of the system a command uses: a compile no startup file, and a link of
   objects no header.  Asking for less finds more commands the same toolchain */
static ToolchainRequest toolchain_needed(const Invocation &invocation)
{
    ToolchainRequest request = invocation.toolchain;
    bool compiles = false;
    for (const Input &input : invocation.inputs)
        compiles = compiles || std::holds_alternative<SourceInput>(input);
    if (!compiles)
        request.standard_includes = request.compiler_includes =
            request.cxx_standard_includes = false;
    if (invocation.action != Action::Link)
        request.startup_files = request.default_libraries = false;
    return request;
}

/* null: there is none, and `status` and `diagnostics` say why */
const Toolchain *Session::toolchain_share(const Invocation &invocation,
                                          Status &status,
                                          Diagnostics &diagnostics)
{
    const ToolchainRequest request = toolchain_needed(invocation);
    /* (given files can hide the system's: those commands get their own) */
    const bool shares = invocation.given_files.empty();
    const uint64_t key =
        shares ? toolchain_key(request, invocation.directory) : 0;
    /* held while it is looked for: others would look for the same one */
    const port::Lock lock(toolchain_mutex);
    if (shares) {
        const auto before = toolchain_of.find(key);
        if (before != toolchain_of.end()) {
            status = Status::Ok;
            return before->second;
        }
    }
    Files files(invocation.directory, invocation.given_files);
    Result<Toolchain> found = toolchain_find(request, files);
    status = found.status;
    diagnostics = std::move(found.diagnostics);
    if (status != Status::Ok)
        return nullptr;
    const Toolchain *toolchain = &toolchains.add(std::move(found.value));
    if (shares)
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

Status Session::run(Invocation invocation, const Reporter &reporter,
                    const StopFlag *stop)
{
    const Result<PreparedCommand> prepared = prepare(std::move(invocation));
    if (reporter.prepared)
        reporter.prepared(reporter.context, prepared.diagnostics);
    Status status = prepared.status;
    if (status != Status::Ok)
        return status;

    /* (one after the other, until compile() gives any object) */
    const Plan &plan = prepared.value.plan;
    Kept<CompileResult> results; /* the link reads their bytes */
    for (const CompileJob &job : plan.compiles) {
        const CompileResult &result = results.add(compile(job, stop));
        if (reporter.compiled)
            reporter.compiled(reporter.context, job, result);
        if (status == Status::Ok)
            status = result.status;
    }
    if (!plan.link || status != Status::Ok)
        return status;
    common::Owned<common::vector<LinkObject>> objects;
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

Status Prefix::open(const CompileJob & /*like*/, Diagnostics &diagnostics)
{
    return unimplemented(diagnostics, "sharing headers");
}

CompileResult Prefix::compile_with(const CompileJob &job) const
{
    return session->compile(job);
}

} // namespace vroom
