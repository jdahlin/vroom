/*
 * session.cpp: the session and its jobs (vroom/session.h).
 * run() is written; the jobs it runs are stubs.
 */
#include "vroom/session.h"

#include <utility>

#include "vroom/prefix.h"

namespace vroom
{

/* why no job may start now; Ok: it may */
Status Session::refused(const StopFlag *stop) const
{
    if (!usable())
        return Status::InternalError;
    return stop_requested(stop) ? Status::Cancelled : Status::Ok;
}

/* (nothing is kept between jobs yet) */
void Session::files_changed(
    common::VspanRange<const std::string_view> /*paths*/)
{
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
                         common::VspanRange<const ObjectInput> objects,
                         const StopFlag *stop)
{
    LinkResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
    for (const PlannedLinkInput &input : job.inputs) {
        const auto *compiled = std::get_if<CompiledInput>(&input);
        if (!compiled || compiled->compile < objects.size())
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

Result<PreparedCommand> Session::prepare(Invocation invocation)
{
    Result<PreparedCommand> result;
    Files files(invocation.directory, invocation.given_files);
    Result<Toolchain> found = toolchain_find(invocation.toolchain, files);
    result.status = found.status;
    result.diagnostics = std::move(found.diagnostics);
    if (result.status != Status::Ok)
        return result;
    Result<Plan> planned = plan_make(invocation, found.value);
    result.status = planned.status;
    for (const Diagnostic &diagnostic : planned.diagnostics.all())
        result.diagnostics.add(diagnostic);
    if (result.status == Status::Ok)
        result.value = {.invocation = std::move(invocation),
                        .toolchain = std::move(found.value),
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

    /* (one after the other, until compile() gives any object; then they are
       also not copied here to outlive their results) */
    const Plan &plan = prepared.value.plan;
    Storage kept;
    common::Owned<common::vector<ObjectInput>> objects;
    for (const CompileJob &job : plan.compiles) {
        const CompileResult result = compile(job, stop);
        if (reporter.compiled)
            reporter.compiled(reporter.context, job, result);
        if (status == Status::Ok)
            status = result.status;
        objects.push_back({.name = job.source.path,
                           .contents = kept.array_copy<uint8_t>(
                               {result.output.begin(), result.output.end()})});
    }
    if (!plan.link || status != Status::Ok)
        return status;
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
