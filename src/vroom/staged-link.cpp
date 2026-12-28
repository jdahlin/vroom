/* staged-link.cpp: objects collected as they come (vroom/staged-link.h). */
#include "vroom/staged-link.h"

namespace vroom
{

static bool takes_compile(const LinkJob &job, uint32_t compile)
{
    for (const PlannedLinkInput &input : job.inputs)
        if (const auto *compiled = std::get_if<CompiledInput>(&input))
            if (compiled->compile == compile)
                return true;
    return false;
}

static Status object_refuse(Diagnostics &diagnostics, std::string_view message,
                            std::string_view name = {})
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
}

Status StagedLink::object_add(uint32_t compile, const ObjectInput &object,
                              Diagnostics &diagnostics)
{
    if (!takes_compile(*job, compile))
        return object_refuse(diagnostics, "the link takes no such object",
                             object.name);
    while (objects.size() <= compile)
        objects.push_back(std::nullopt);
    if (objects[compile])
        return object_refuse(diagnostics, "the link has this object already",
                             object.name);
    objects[compile] = object;
    return Status::Ok;
}

LinkResult StagedLink::finish(const StopFlag *stop)
{
    common::Owned<common::vector<ObjectInput>> all;
    for (uint32_t i = 0; i < objects.size(); i++) {
        if (!objects[i] && takes_compile(*job, i)) {
            LinkResult result;
            result.status =
                object_refuse(result.diagnostics, "an object is missing");
            return result;
        }
        all.push_back(objects[i].value_or(ObjectInput{}));
    }
    return session->link(*job, all, stop); /* (which sees those behind) */
}

} // namespace vroom
