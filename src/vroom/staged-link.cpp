/* staged-link.cpp: objects collected as they come (vroom/staged-link.h). */
#include "vroom/staged-link.h"

namespace vroom
{

static bool is_object(const PlannedLinkInput &input)
{
    const auto *given = std::get_if<LinkInput>(&input);
    return !given || given->kind == LinkInputKind::File;
}

static Status object_refuse(Diagnostics &diagnostics, std::string_view message,
                            std::string_view name)
{
    diagnostics.add({.severity = Severity::Error,
                     .id = "link-object",
                     .message = message,
                     .location = {.path = name}});
    return Status::Failed;
}

StagedLink::StagedLink(Session &with, const LinkJob &what)
    : session(&with), job(&what)
{
    for (uint32_t i = 0; i < what.inputs.size(); i++)
        objects.push_back(std::nullopt);
}

Status StagedLink::object_add(uint32_t input, const ObjectInput &object,
                              Diagnostics &diagnostics)
{
    if (input >= objects.size() || !is_object(job->inputs[input]))
        return object_refuse(diagnostics, "the link takes no such object",
                             object.name);
    if (objects[input])
        return object_refuse(diagnostics, "the link has this object already",
                             object.name);
    objects[input] = object;
    return Status::Ok;
}

LinkResult StagedLink::finish(const StopFlag *stop)
{
    return session->link(*job, objects, stop); /* (sees what is missing) */
}

} // namespace vroom
