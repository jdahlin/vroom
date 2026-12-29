/* diagnostic.cpp: the diagnostics of one operation, kept (vroom/diagnostic.h). */
#include "vroom/diagnostic.h"

namespace vroom
{

SourceRange Diagnostics::copy_of(const SourceRange &range)
{
    SourceRange copy = range;
    copy.begin.path = storage.text_copy(range.begin.path);
    return copy;
}

Diagnostic Diagnostics::copy_of(const Diagnostic &diagnostic)
{
    Diagnostic copy = diagnostic;
    copy.id = storage.text_copy(diagnostic.id);
    copy.message = storage.text_copy(diagnostic.message);
    copy.group = storage.text_copy(diagnostic.group);
    copy.location.path = storage.text_copy(diagnostic.location.path);
    copy.help = storage.text_copy(diagnostic.help);
    copy.source_line = storage.text_copy(diagnostic.source_line);

    common::Owned<common::vector<SourceLocation>> included;
    for (const SourceLocation &from : diagnostic.included_from)
        included.push_back({.path = storage.text_copy(from.path),
                            .line = from.line,
                            .column = from.column});
    copy.included_from = storage.array_copy<SourceLocation>(included);

    common::Owned<common::vector<DiagnosticRange>> ranges;
    for (const DiagnosticRange &range : diagnostic.ranges)
        ranges.push_back({.range = copy_of(range.range),
                          .label = storage.text_copy(range.label)});
    copy.ranges = storage.array_copy<DiagnosticRange>(ranges);

    common::Owned<common::vector<DiagnosticFix>> fixes;
    for (const DiagnosticFix &fix : diagnostic.fixes)
        fixes.push_back({.range = copy_of(fix.range),
                         .replacement = storage.text_copy(fix.replacement)});
    copy.fixes = storage.array_copy<DiagnosticFix>(fixes);

    common::Owned<common::vector<Diagnostic>> notes;
    for (const Diagnostic &note : diagnostic.notes)
        notes.push_back(copy_of(note));
    copy.notes = storage.array_copy<Diagnostic>(notes);
    return copy;
}

void Diagnostics::add(const Diagnostic &diagnostic)
{
    records.push_back(copy_of(diagnostic));
    if (diagnostic.severity >= Severity::Error)
        error_seen = true;
}

Status refuse(Diagnostics &diagnostics, Status status, std::string_view id,
              std::initializer_list<std::string_view> message)
{
    Storage text;
    diagnostics.add({.severity = Severity::Error,
                     .id = id,
                     .message = text.text_join(message)});
    return status;
}

Status unimplemented(Diagnostics &diagnostics, std::string_view operation)
{
    diagnostics.add({.severity = Severity::Error,
                     .id = "vroom-unimplemented",
                     .message = operation});
    return Status::Unimplemented;
}

} // namespace vroom
