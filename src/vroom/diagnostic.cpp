/* diagnostic.cpp: the diagnostics of one operation, kept (vroom/diagnostic.h). */
#include "vroom/diagnostic.h"

namespace vroom
{

void Diagnostics::add(const Diagnostic &diagnostic)
{
    Diagnostic copy = diagnostic;
    copy.id = storage.text_copy(diagnostic.id);
    copy.message = storage.text_copy(diagnostic.message);
    copy.location.path = storage.text_copy(diagnostic.location.path);
    records.push_back(copy);
    if (diagnostic.severity >= Severity::Error)
        error_seen = true;
}

Status unimplemented(Diagnostics &diagnostics, std::string_view operation)
{
    diagnostics.add({.severity = Severity::Error,
                     .id = "vroom-unimplemented",
                     .message = operation,
                     .location = {}});
    return Status::Unimplemented;
}

} // namespace vroom
