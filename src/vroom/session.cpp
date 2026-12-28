/*
 * session.cpp: the session and its jobs (vroom/session.h).
 * run() is written; the jobs it runs are stubs.
 */
#include "vroom/session.h"
#include "vroom/prefix.h"

namespace vroom
{

CompileResult Session::compile(const CompileJob & /*job*/)
{
    CompileResult result;
    result.status = unimplemented(result.diagnostics, "compiling");
    return result;
}

LinkResult Session::link(const LinkJob & /*job*/,
                         common::VspanRange<const CompileResult> /*compiles*/)
{
    LinkResult result;
    result.status = unimplemented(result.diagnostics, "linking");
    return result;
}

ArchiveResult Session::archive(const ArchiveJob & /*job*/)
{
    ArchiveResult result;
    result.status = unimplemented(result.diagnostics, "archiving");
    return result;
}

Status Session::run(const Invocation &invocation, const Reporter &reporter)
{
    Diagnostics diagnostics;
    Toolchain toolchain;
    Plan plan;
    Status status =
        toolchain_find(invocation.toolchain, toolchain, diagnostics);
    if (status == Status::Ok)
        status = plan_make(invocation, toolchain, plan, diagnostics);
    if (reporter.prepared)
        reporter.prepared(reporter.context, diagnostics);
    if (status != Status::Ok)
        return status;

    /* (one after the other, and the objects not kept for the link, until
       compile() gives any) */
    for (const CompileJob &job : plan.compiles) {
        const CompileResult result = compile(job);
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
    const LinkResult result = link(*plan.link, {});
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
