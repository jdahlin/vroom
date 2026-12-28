/*
 * session.cpp: the session and its jobs (vroom/session.h).
 * run() is written; the jobs it runs are stubs.
 */
#include "vroom/session.h"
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

LinkResult Session::link(const LinkJob & /*job*/,
                         common::VspanRange<const CompileResult> /*compiles*/,
                         const StopFlag *stop)
{
    LinkResult result;
    result.status = refused(stop);
    if (result.status != Status::Ok)
        return result;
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

Status Session::run(const Invocation &invocation, const Reporter &reporter,
                    const StopFlag *stop)
{
    Diagnostics diagnostics;
    Toolchain toolchain;
    Plan plan;
    Files files(invocation.directory, invocation.given_files);
    Status status =
        toolchain_find(invocation.toolchain, files, toolchain, diagnostics);
    if (status == Status::Ok)
        status = plan_make(invocation, toolchain, plan, diagnostics);
    if (reporter.prepared)
        reporter.prepared(reporter.context, diagnostics);
    if (status != Status::Ok)
        return status;

    /* (one after the other, and the objects not kept for the link, until
       compile() gives any) */
    for (const CompileJob &job : plan.compiles) {
        const CompileResult result = compile(job, stop);
        if (reporter.compiled)
            reporter.compiled(reporter.context, job, result);
        if (status == Status::Ok)
            status = result.status;
    }
    if (!plan.link || status != Status::Ok)
        return status;
    if (!plan.compiles.empty()) {
        Diagnostics link_diagnostics;
        status = unimplemented(link_diagnostics,
                               "linking what the same command compiled");
        if (reporter.prepared)
            reporter.prepared(reporter.context, link_diagnostics);
        return status;
    }
    const LinkResult result = link(*plan.link, {}, stop);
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
