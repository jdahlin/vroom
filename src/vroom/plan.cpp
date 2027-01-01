/*
 * plan.cpp: an invocation cut into jobs (plan_make, vroom/plan.h).
 *
 * The link's inputs keep the command's order: a source stands in it as the
 * object that its compile will give, between the inputs it was written between.
 */
#include "vroom/plan.h"

#include <utility>

namespace vroom
{

static Result<Plan> plan_refuse(std::string_view id, std::string_view message,
                                std::string_view path = {})
{
    Result<Plan> refused;
    refused.diagnostics.add({.severity = Severity::Error,
                             .id = id,
                             .message = message,
                             .location = {.path = path}});
    return refused;
}

/* a link's compiles make objects */
static CompileAction compile_action(Action action)
{
    switch (action) {
    case Action::Preprocess:
        return CompileAction::Preprocess;
    case Action::Dependencies:
        return CompileAction::Dependencies;
    case Action::ModuleDependencies:
        return CompileAction::ModuleDependencies;
    case Action::Check:
        return CompileAction::Check;
    case Action::Assembly:
        return CompileAction::Assembly;
    case Action::Object:
    case Action::Link:
        break;
    }
    return CompileAction::Object;
}

static CompileJob
compile_job_make(const Invocation &invocation, const SourceInput &source,
                 common::VspanRange<const IncludeDirectory> system_directories)
{
    const Target &target = invocation.toolchain.target;
    SourceInput resolved = source;
    resolved.language =
        language_options_resolve(source.language, invocation.codegen, target);
    return {.place = {.directory = invocation.directory,
                      .given_files = invocation.given_files},
            .time = invocation.time,
            .action = compile_action(invocation.action),
            .source = resolved,
            .target = target,
            .preprocessor = invocation.preprocessor,
            .system_directories = system_directories,
            .codegen = codegen_options_resolve(invocation.codegen, target,
                                               source.language),
            .diagnostics = invocation.diagnostics,
            .inspection = invocation.inspection};
}

/* what of the toolchain's headers the source can include */
static common::VspanRange<const IncludeDirectory>
source_headers(const Invocation &invocation, const SourceInput &source,
               const Toolchain &toolchain, CxxLibrary library, Storage &storage)
{
    if (std::holds_alternative<RustOptions>(source.language))
        return {};
    HeaderUse use = invocation.headers;
    use.cxx_library =
        use.cxx_library && std::holds_alternative<CxxOptions>(source.language);
    const auto own = invocation.cxx_library_directories;
    if (own.empty() || !use.cxx_library || !use.c_library)
        return toolchain_headers(toolchain, use, library, storage);
    use.cxx_library = false;
    common::Owned<common::vector<IncludeDirectory>> all;
    for (const std::string_view path : own)
        all.push_back({.kind = IncludeKind::System, .path = path});
    all.append_range(toolchain_headers(toolchain, use, library, storage));
    return storage.array_copy<IncludeDirectory>(all);
}

/* the compiled library that Rust sources of the plan leave functions to, or
   nothing */
static std::string_view rust_library(const Plan &plan)
{
    for (const CompileJob &job : plan.compiles)
        if (const auto *rust = std::get_if<RustOptions>(&job.source.language))
            if (!rust->library_object.empty() &&
                rust->part == RustPart::Program)
                return rust->library_object;
    return {};
}

/* a compile of the plan writes this file */
static bool output_is_taken(const Plan &plan, std::string_view output)
{
    for (const CompileJob &job : plan.compiles)
        if (!output.empty() && job.source.outputs.main == output)
            return true;
    return false;
}

/* what the target has not; empty: it has all */
static std::string_view unsupported_choice(const Invocation &invocation)
{
    const ProcessorChoices unsupported = choices_unsupported(
        invocation.codegen.settings, invocation.toolchain.target);
    if (unsupported.has(ProcessorChoice::CodeModel))
        return "the target has no such code model";
    if (unsupported.has(ProcessorChoice::StrictAlignment))
        return "the target has no strict alignment";
    if (unsupported.has(ProcessorChoice::CallThunks))
        return "the target has no thunks for indirect calls";
    if (unsupported.has(ProcessorChoice::CpuFeatures))
        return "the target has no such processor features";
    if (invocation.cxx_library == CxxLibrary::Vroom &&
        invocation.toolchain.target.system != System::Linux)
        return "vroom's own C++ library is for Linux only so far";
    return {};
}

static LinkJob link_job_make(const Invocation &invocation,
                             const Toolchain &toolchain,
                             common::VspanRange<const PlannedLinkInput> own,
                             const RuntimeInputs &around, Storage &storage)
{
    LinkOptions options = invocation.link;
    if (options.sysroot.empty())
        options.sysroot = toolchain.sysroot;
    if (options.entry.empty())
        options.entry = around.entry;
    if (auto *wasm = std::get_if<WasmLinkOptions>(&options.format))
        wasm->shared_memory = invocation.runtime.threads;
    const bool is_loaded =
        options.kind == LinkOutput::Executable ||
        options.kind == LinkOutput::PositionIndependentExecutable;
    common::Owned<common::vector<PlannedLinkInput>> inputs;
    for (const LinkInput &input : around.before)
        inputs.push_back(input);
    for (const PlannedLinkInput &input : own)
        inputs.push_back(input);
    for (const LinkInput &input : around.after)
        inputs.push_back(input);
    return {.place = {.directory = invocation.directory,
                      .given_files = invocation.given_files},
            .time = invocation.time,
            .target = invocation.toolchain.target,
            .options = options,
            .inputs = storage.array_copy<PlannedLinkInput>(inputs),
            .system_library_directories = toolchain.library_directories,
            .dynamic_linker =
                is_loaded ? toolchain.dynamic_linker : std::string_view()};
}

Result<Plan> plan_make(const Invocation &invocation, const Toolchain &toolchain)
{
    if (invocation.inputs.empty())
        return plan_refuse("no-input", "no input files");
    const std::string_view unsupported = unsupported_choice(invocation);
    if (!unsupported.empty())
        return plan_refuse("unsupported-by-target", unsupported);

    const CxxLibrary library = invocation.cxx_library.value_or(
        cxx_library_default(invocation.toolchain.target));
    Result<Plan> result;
    Plan &plan = result.value;
    common::Owned<common::vector<PlannedLinkInput>> link_inputs;
    for (const Input &input : invocation.inputs) {
        if (const auto *given = std::get_if<LinkInput>(&input)) {
            link_inputs.push_back(*given);
            continue;
        }
        const auto *source = std::get_if<SourceInput>(&input);
        if (output_is_taken(plan, source->outputs.main))
            return plan_refuse("output-taken",
                               "two sources have the same output file",
                               source->outputs.main);
        if (!source->is_header)
            link_inputs.push_back(
                CompiledInput{.compile = plan.compiles.size()});
        plan.compiles.push_back(
            compile_job_make(invocation, *source,
                             source_headers(invocation, *source, toolchain,
                                            library, plan.storage)));
        /* (its headers include little: what others bring is not there) */
        plan.compiles.back().preprocessor.forgotten_headers_included =
            library == CxxLibrary::Vroom &&
            std::holds_alternative<CxxOptions>(source->language);
    }
    plan.compiles.shrink_to_fit(); /* (plans are kept by the thousand) */
    result.status = Status::Ok;
    /* (headers alone make precompiled headers, and no program) */
    if (invocation.action != Action::Link || link_inputs.empty())
        return result;

    if (output_is_taken(plan, invocation.link.output))
        return plan_refuse("output-taken",
                           "a source and the link have the same output file",
                           invocation.link.output);
    Result<RuntimeInputs> around = toolchain_runtime(
        toolchain, invocation.link, invocation.runtime, library, plan.storage);
    if (around.status != Status::Ok) {
        Result<Plan> failed;
        failed.status = around.status;
        failed.diagnostics = std::move(around.diagnostics);
        return failed;
    }
    result.diagnostics = std::move(around.diagnostics);
    const std::string_view rust = rust_library(plan);
    if (!rust.empty()) {
        for (const CompileJob &job : plan.compiles)
            if (const auto *of = std::get_if<RustOptions>(&job.source.language))
                for (const std::string_view object : of->crate_objects)
                    link_inputs.push_back(LinkInput{.text = object});
        link_inputs.push_back(LinkInput{.text = rust});
    }
    plan.link = link_job_make(invocation, toolchain, link_inputs, around.value,
                              plan.storage);
    /* (it has all of std) */
    if (!rust.empty())
        plan.link->options.collect_garbage = true;
    return result;
}

} // namespace vroom
