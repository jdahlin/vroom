/* debug-bundle.cpp: OUT.dSYM by dsymutil (debug-bundle.h). */
#include "debug-bundle.h"

#include <array>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "port/fd.h"
#include "port/process.h"
#include "port/tree.h"

namespace vxx
{

static bool is_wanted(const vroom::Plan &plan)
{
    if (!plan.link || plan.link->target.system != vroom::System::Darwin)
        return false;
    for (const vroom::CompileJob &job : plan.compiles)
        if (job.action == vroom::CompileAction::Object &&
            job.codegen.settings.debug.level != vroom::DebugInfo::None)
            return true;
    return false;
}

static std::string_view output_of(const vroom::LinkJob &link,
                                  vroom::Storage &storage)
{
    const std::string_view output = link.options.output;
    if (output.starts_with('/') || link.place.directory.empty())
        return storage.text_copy(output);
    return storage.text_join({link.place.directory, "/", output});
}

DebugBundle::~DebugBundle()
{
    if (!directory.empty())
        port::tree_remove(directory.data());
}

void DebugBundle::objects_place(vroom::Plan &plan,
                                vroom::Diagnostics &diagnostics)
{
    if (!is_wanted(plan))
        return;
    std::string_view pattern =
        storage.text_join({output_of(*plan.link, storage), ".objects-XXXXXX"});
    common::Owned<common::vector<char>> made;
    made.append_range(pattern);
    made.push_back(0);
    if (!mkdtemp(made.data())) {
        diagnostics.add(
            {.severity = vroom::Severity::Warning,
             .id = "debug-bundle",
             .message = storage.text_join(
                 {"no debug information is collected: cannot make the "
                  "directory '",
                  pattern, "': ", strerror(errno)})});
        return;
    }
    directory = storage.text_copy(made.data());
    for (uint32_t i = 0; i < plan.compiles.size(); i++) {
        vroom::CompileJob &job = plan.compiles[i];
        if (job.action != vroom::CompileAction::Object ||
            !job.source.outputs.main.empty())
            continue;
        std::array<char, 16> name{};
        snprintf(name.data(), name.size(), "/%u.o", i);
        job.source.outputs.main = storage.text_join({directory, name.data()});
    }
    /* (a link takes an object that is a file by its name) */
    common::Owned<common::vector<vroom::PlannedLinkInput>> inputs;
    for (const vroom::PlannedLinkInput &input : plan.link->inputs) {
        const auto *compiled = std::get_if<vroom::CompiledInput>(&input);
        if (!compiled) {
            inputs.push_back(input);
            continue;
        }
        inputs.push_back(vroom::LinkInput{
            .text = plan.compiles[compiled->compile].source.outputs.main});
    }
    plan.link->inputs = storage.array_copy<vroom::PlannedLinkInput>(inputs);
}

void DebugBundle::collect(const vroom::Plan &plan, int stream,
                          vroom::Diagnostics &diagnostics)
{
    if (directory.empty())
        return;
    const std::string_view output = output_of(*plan.link, storage);
    std::array<std::string_view, 4> words = {
        "dsymutil", output, "-o", storage.text_join({output, ".dSYM"})};
    std::array<char *, words.size() + 1> arguments{};
    for (size_t i = 0; i < words.size(); i++)
        arguments[i] = const_cast<char *>(words[i].data());
    if (!port::process_run_in("dsymutil", arguments.data(), ".", stream))
        return;
    diagnostics.add({.severity = vroom::Severity::Warning,
                     .id = "debug-bundle",
                     .message = storage.text_join(
                         {"dsymutil failed: '", plan.link->options.output,
                          "' has no debug information"})});
}

} // namespace vxx
