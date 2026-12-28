/*
 * plan.cpp: an invocation cut into jobs (plan_make, vroom/plan.h).
 *
 * The link's inputs keep the command's order: a source stands in it as the
 * object that its compile will give, between the inputs it was written between.
 */
#include "vroom/plan.h"

namespace vroom
{

static Status plan_refuse(Diagnostics &diagnostics, std::string_view id,
                          std::string_view message, std::string_view path = {})
{
    diagnostics.add({.severity = Severity::Error,
                     .id = id,
                     .message = message,
                     .location = {.path = path}});
    return Status::Failed;
}

static CompileJob
compile_job_make(const Invocation &invocation, const SourceInput &source,
                 common::VspanRange<const IncludeDirectory> system_directories)
{
    const Target &target = invocation.toolchain.target;
    Action action = invocation.action;
    if (action == Action::Link)
        action = Action::Object;
    SourceInput resolved = source;
    resolved.language =
        language_options_resolve(source.language, invocation.codegen, target);
    return {.place = {.directory = invocation.directory,
                      .given_files = invocation.given_files},
            .time = invocation.time,
            .action = action,
            .source = resolved,
            .target = target,
            .preprocessor = invocation.preprocessor,
            .system_directories = system_directories,
            .codegen = codegen_options_resolve(invocation.codegen, target,
                                               source.language),
            .diagnostics = invocation.diagnostics,
            .inspection = invocation.inspection};
}

/* two compiles of one command would write one file */
static bool output_is_taken(const Plan &plan, std::string_view output)
{
    for (const CompileJob &job : plan.compiles)
        if (!output.empty() && job.source.outputs.main == output)
            return true;
    return false;
}

static Status link_job_make(const Invocation &invocation,
                            const Toolchain &toolchain,
                            common::VspanRange<const LinkInput> own, Plan &plan,
                            Diagnostics &diagnostics)
{
    ToolchainLinkInputs around;
    const Status status =
        toolchain_link_inputs(invocation.toolchain, toolchain,
                              invocation.link.kind, around, diagnostics);
    if (status != Status::Ok)
        return status;

    common::Owned<common::vector<LinkInput>> inputs;
    for (const LinkInput &input : around.before)
        inputs.push_back(input);
    for (const LinkInput &input : own)
        inputs.push_back(input);
    for (const LinkInput &input : around.after)
        inputs.push_back(input);
    plan.link =
        LinkJob{.place = {.directory = invocation.directory,
                          .given_files = invocation.given_files},
                .time = invocation.time,
                .target = invocation.toolchain.target,
                .options = invocation.link,
                .inputs = plan.storage.array_copy<LinkInput>(inputs),
                .system_library_directories = toolchain.library_directories,
                .dynamic_linker = toolchain.dynamic_linker};
    return Status::Ok;
}

Status plan_make(const Invocation &invocation, const Toolchain &toolchain,
                 Plan &plan, Diagnostics &diagnostics)
{
    if (invocation.inputs.empty())
        return plan_refuse(diagnostics, "no-input", "no input files");

    common::Owned<common::vector<LinkInput>> link_inputs;
    for (const Input &input : invocation.inputs) {
        if (const auto *given = std::get_if<LinkInput>(&input)) {
            link_inputs.push_back(*given);
            continue;
        }
        const auto *source = std::get_if<SourceInput>(&input);
        if (output_is_taken(plan, source->outputs.main))
            return plan_refuse(diagnostics, "output-taken",
                               "two sources have the same output file",
                               source->outputs.main);
        if (!source->is_header)
            link_inputs.push_back({.kind = LinkInputKind::Compiled,
                                   .text = {},
                                   .compile = plan.compiles.size()});
        plan.compiles.push_back(compile_job_make(
            invocation, *source, toolchain.include_directories));
    }
    /* (headers alone make precompiled headers, and no program) */
    if (invocation.action != Action::Link || link_inputs.empty())
        return Status::Ok;
    return link_job_make(invocation, toolchain, link_inputs, plan, diagnostics);
}

} // namespace vroom
