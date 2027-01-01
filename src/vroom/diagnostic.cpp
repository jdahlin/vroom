/* diagnostic.cpp: the diagnostics of one operation, kept (vroom/diagnostic.h). */
#include "vroom/diagnostic.h"

#include "diag/diagnostic-groups.h"
#include "vroom/options.h"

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
    copy.drawing = storage.text_copy(diagnostic.drawing);
    copy.label = storage.text_copy(diagnostic.label);
    if (diagnostic.source_line)
        copy.source_line = storage.text_copy(*diagnostic.source_line);

    common::Owned<common::vector<SourceLocation>> included;
    for (const SourceLocation &from : diagnostic.included_from) {
        SourceLocation at = from;
        at.path = storage.text_copy(from.path);
        included.push_back(at);
    }
    copy.included_from = storage.array_copy<SourceLocation>(included);

    common::Owned<common::vector<DiagnosticRange>> ranges;
    for (const DiagnosticRange &range : diagnostic.ranges)
        ranges.push_back({.range = copy_of(range.range),
                          .label = storage.text_copy(range.label)});
    copy.ranges = storage.array_copy<DiagnosticRange>(ranges);

    common::Owned<common::vector<DiagnosticFix>> fixes;
    for (const DiagnosticFix &fix : diagnostic.fixes)
        fixes.push_back({.range = copy_of(fix.range),
                         .replacement = storage.text_copy(fix.replacement),
                         .applicability = fix.applicability});
    copy.fixes = storage.array_copy<DiagnosticFix>(fixes);

    common::Owned<common::vector<Diagnostic>> notes;
    for (const Diagnostic &note : diagnostic.notes)
        notes.push_back(copy_of(note));
    copy.notes = storage.array_copy<Diagnostic>(notes);
    return copy;
}

uint32_t Diagnostics::source_add(const DiagnosticSource &source)
{
    DiagnosticSource copy = source;
    copy.path = storage.text_copy(source.path);
    copy.text = storage.text_copy(source.text);
    copy.included_from.path = storage.text_copy(source.included_from.path);
    texts.push_back(copy);
    return texts.size();
}

void Diagnostics::add(const Diagnostic &diagnostic)
{
    records.push_back(copy_of(diagnostic));
    if (diagnostic.severity >= Severity::Error)
        error_seen = true;
}

void Diagnostics::move_to_front(uint32_t first)
{
    std::rotate(records.begin(), records.begin() + first, records.end());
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
    Storage text;
    diagnostics.add(
        {.severity = Severity::Error,
         .id = "vroom-unimplemented",
         .message = text.text_join({operation, " is not implemented yet"})});
    return Status::Unimplemented;
}

bool warning_group_known(std::string_view name)
{
    /* those that clang has not */
    static constexpr std::array own = {std::string_view("lambda-escape"),
                                       std::string_view("missing-include"),
                                       std::string_view("vcc-lint-naming")};
    for (const std::string_view group : own)
        if (group == name)
            return true;
    for (const auto &group : diag::diagnostic_groups)
        if (!name.empty() && group.name == name)
            return true;
    return false;
}

} // namespace vroom
