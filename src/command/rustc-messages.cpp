/*
 * rustc-messages.cpp: messages for cargo and for editors, a line of JSON each
 * (command/rustc.h).
 *
 * What a person reads of one is in it, as the command would have written it
 * without JSON: cargo prints that.
 */
#include <algorithm>
#include <array>
#include <stdio.h>

#include "command/rustc.h"
#include "common/json.h"
#include "text.h"

namespace command::rustc
{

using vroom::Diagnostic;
using vroom::Severity;
using vroom::SourceRange;

namespace
{
struct Span {
    SourceRange range;
    std::string_view label;
    bool is_primary = false;
    std::string_view line; /* the source's; empty: not known */
    const vroom::DiagnosticFix *fix = nullptr;
};

class Writer
{
  public:
    explicit Writer(common::Buffer &to) : text(to)
    {
    }
    void add(std::string_view part)
    {
        common::buffer_append(&text, part.data(), part.size());
    }
    void string(std::string_view part)
    {
        common::json_string_append(text, part);
    }
    void number(uint32_t value)
    {
        std::array<char, 16> digits{};
        const int size = snprintf(digits.data(), digits.size(), "%u", value);
        add({digits.data(), static_cast<size_t>(size)});
    }
    /* a string, or null without one */
    void string_or_null(std::string_view part)
    {
        if (part.empty())
            add("null");
        else
            string(part);
    }
    void member(std::string_view name, uint32_t value)
    {
        add(name);
        number(value);
    }
    void span(const Span &span);
    void spans(const Diagnostic &diagnostic);
    void children(const Diagnostic &diagnostic);
    /* "message", "code", "level" and "spans" */
    void head(const Diagnostic &diagnostic);

  private:
    common::Buffer &text;
};
} // namespace

static std::string_view level_of(Severity severity)
{
    switch (severity) {
    case Severity::Note:
    case Severity::Remark:
        return "note";
    case Severity::Warning:
        return "warning";
    case Severity::Error:
    case Severity::Fatal:
        break;
    }
    return "error";
}

static std::string_view name_of(vroom::Applicability applicability)
{
    switch (applicability) {
    case vroom::Applicability::Certain:
        return "MachineApplicable";
    case vroom::Applicability::Maybe:
        return "MaybeIncorrect";
    case vroom::Applicability::HasPlaceholders:
        return "HasPlaceholders";
    case vroom::Applicability::Unknown:
        break;
    }
    return "Unspecified";
}

/* "... [E0308]": rustc's code, which is behind the front end's message */
static std::string_view code_cut(std::string_view &message)
{
    static constexpr size_t length = 5;
    if (!message.ends_with(']') || message.size() < length + 3)
        return {};
    const size_t begins = message.size() - length - 3;
    const std::string_view end = text_after(message, begins);
    if (!end.starts_with(" [E"))
        return {};
    const std::string_view code = text_first(text_after(end, 2), length);
    for (const char c : text_after(code, 1))
        if (c < '0' || c > '9')
            return {};
    message = text_first(message, begins);
    return code;
}

void Writer::span(const Span &span)
{
    const SourceRange &range = span.range;
    const vroom::SourceLocation &begin = range.begin;
    add(R"({"file_name":)");
    string(begin.path);
    member(R"(,"byte_start":)", begin.offset);
    member(R"(,"byte_end":)", std::max(range.end_offset, begin.offset));
    member(R"(,"line_start":)", begin.line);
    member(R"(,"line_end":)", range.end_line);
    member(R"(,"column_start":)", begin.column);
    member(R"(,"column_end":)", range.end_column);
    add(R"(,"is_primary":)");
    static constexpr auto truths =
        std::to_array<std::string_view>({"false", "true"});
    add(truths[size_t{span.is_primary}]);
    add(R"(,"text":[)");
    if (!span.line.empty() && begin.line == range.end_line) {
        add(R"({"text":)");
        string(span.line);
        member(R"(,"highlight_start":)", begin.column);
        member(R"(,"highlight_end":)", range.end_column);
        add("}");
    }
    add(R"(],"label":)");
    string_or_null(span.label);
    add(R"(,"suggested_replacement":)");
    if (span.fix)
        string(span.fix->replacement);
    else
        add("null");
    add(R"(,"suggestion_applicability":)");
    std::string_view applicability;
    if (span.fix)
        applicability = name_of(span.fix->applicability);
    string_or_null(applicability);
    add(R"(,"expansion":null})");
}

void Writer::spans(const Diagnostic &diagnostic)
{
    const vroom::SourceLocation &at = diagnostic.location;
    if (at.path.empty())
        return;
    /* the location, up to where a range from there ends */
    Span primary = {.range = {.begin = at,
                              .end_line = at.line,
                              .end_column = at.column + 1,
                              .end_offset = at.offset + 1},
                    .label = diagnostic.label,
                    .is_primary = true,
                    .line = diagnostic.source_line.value_or("")};
    const vroom::DiagnosticRange *same = nullptr;
    for (const vroom::DiagnosticRange &one : diagnostic.ranges) {
        const vroom::SourceLocation &begin = one.range.begin;
        if (!same && begin.line == at.line && begin.column == at.column)
            same = &one;
    }
    if (same)
        primary.range = same->range;
    if (same && primary.label.empty())
        primary.label = same->label;
    span(primary);
    for (const vroom::DiagnosticRange &one : diagnostic.ranges) {
        if (&one == same)
            continue;
        add(",");
        span({.range = one.range, .label = one.label});
    }
}

void Writer::head(const Diagnostic &diagnostic)
{
    std::string_view message = diagnostic.message;
    const std::string_view code = code_cut(message);
    add(R"("message":)");
    string(message);
    add(R"(,"code":)");
    if (code.empty() && diagnostic.group.empty()) {
        add("null");
    } else {
        add(R"({"code":)");
        if (code.empty())
            string(diagnostic.group);
        else
            string(code);
        add(R"(,"explanation":null})");
    }
    add(R"(,"level":)");
    string(level_of(diagnostic.severity));
    add(R"(,"spans":[)");
    spans(diagnostic);
    add("]");
}

void Writer::children(const Diagnostic &diagnostic)
{
    std::string_view before;
    for (const Diagnostic &note : diagnostic.notes) {
        add(before);
        add("{");
        head(note);
        add(R"(,"children":[],"rendered":null})");
        before = ",";
    }
    if (diagnostic.help.empty() && diagnostic.fixes.empty())
        return;
    add(before);
    add(R"({"message":)");
    string(diagnostic.help);
    add(R"(,"code":null,"level":"help","spans":[)");
    before = {};
    for (const vroom::DiagnosticFix &fix : diagnostic.fixes) {
        add(before);
        span({.range = fix.range, .is_primary = true, .fix = &fix});
        before = ",";
    }
    add(R"(],"children":[],"rendered":null})");
}

void json_diagnostics_print(const vroom::Diagnostics &diagnostics,
                            const MessageOrigin &origin, const JsonLook &look,
                            std::string_view program, common::Buffer &text)
{
    const Presentation presentation = {.source_lines = !look.rendered_short};
    const Surface surface = {.program = program,
                             .color = look.rendered_in_color};
    Writer writer(text);
    for (const Diagnostic &diagnostic : diagnostics.all()) {
        common::Buffer rendered = {};
        diagnostics_print(diagnostics, {&diagnostic, &diagnostic + 1}, origin,
                          presentation, surface, rendered);
        writer.add(R"({"$message_type":"diagnostic",)");
        writer.head(diagnostic);
        writer.add(R"(,"children":[)");
        writer.children(diagnostic);
        writer.add(R"(],"rendered":)");
        writer.string({rendered.p, rendered.n});
        writer.add("}\n");
        common::buffer_release(&rendered);
    }
}

void json_artifact_print(std::string_view path, std::string_view kind,
                         common::Buffer &text)
{
    Writer writer(text);
    writer.add(R"({"$message_type":"artifact","artifact":)");
    writer.string(path);
    writer.add(R"(,"emit":)");
    writer.string(kind);
    writer.add("}\n");
}

} // namespace command::rustc
