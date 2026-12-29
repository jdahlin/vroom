/*
 * clang-diagnostics.cpp: messages in clang's look.
 *
 *   In file included from a.c:1:
 *   a.h:3:9: warning: unused variable 'x' [-Wunused-variable]
 *       3 |     int x;
 *         |         ^
 *
 * Editors and build systems read the lines; tests compare them.
 */
#include <algorithm>
#include <array>
#include <initializer_list>
#include <stdio.h>

#include "command/clang.h"
#include "common/vector.h"

namespace command::clang
{

using vroom::Diagnostic;
using vroom::Severity;
using vroom::SourceLocation;
using vroom::SourceRange;

template <class T> using List = common::Owned<common::vector<T>>;

static constexpr std::string_view color_off = "\033[0m";
static constexpr std::string_view color_bold = "\033[1m";
static constexpr std::string_view color_mark = "\033[0;1;32m";

struct SeverityLook {
    std::string_view word, color;
};
static SeverityLook look_of(Severity severity)
{
    switch (severity) {
    case Severity::Note:
        return {.word = "note: ", .color = "\033[0;1;36m"};
    case Severity::Remark:
        return {.word = "remark: ", .color = "\033[0;1;34m"};
    case Severity::Warning:
        return {.word = "warning: ", .color = "\033[0;1;35m"};
    case Severity::Fatal:
        return {.word = "fatal error: ", .color = "\033[0;1;31m"};
    case Severity::Error:
        break;
    }
    return {.word = "error: ", .color = "\033[0;1;31m"};
}

namespace
{
struct Printer {
    common::Buffer &text;
    const Surface &surface;

    void add(std::initializer_list<std::string_view> parts)
    {
        for (const std::string_view part : parts)
            common::buffer_append(&text, part.data(), part.size());
    }
    void add(uint32_t number)
    {
        std::array<char, 16> digits{};
        const int size = snprintf(digits.data(), digits.size(), "%u", number);
        add({{digits.data(), static_cast<size_t>(size)}});
    }
    void color(std::string_view code)
    {
        if (surface.color)
            add({code});
    }
    void fill(size_t count, std::string_view with)
    {
        for (size_t i = 0; i < count; i++)
            add({with});
    }

    void included_from(const Diagnostic &diagnostic);
    void message(const Diagnostic &diagnostic);
    void source(const Diagnostic &diagnostic);
};
} // namespace

/* outermost first, as the compiler went in */
void Printer::included_from(const Diagnostic &diagnostic)
{
    for (size_t i = diagnostic.included_from.size(); i > 0; i--) {
        const SourceLocation &at = diagnostic.included_from[i - 1];
        add({"In file included from ", at.path, ":"});
        add(at.line);
        add({":\n"});
    }
}

void Printer::message(const Diagnostic &diagnostic)
{
    const SourceLocation &at = diagnostic.location;
    color(color_bold);
    if (at.path.empty()) {
        add({surface.program, ": "});
    } else {
        add({at.path, ":"});
        if (at.line) {
            add(at.line);
            add({":"});
        }
        if (at.line && at.column) {
            add(at.column);
            add({":"});
        }
        add({" "});
    }
    color(color_off);
    const SeverityLook look = look_of(diagnostic.severity);
    color(look.color);
    add({look.word});
    color(color_off);
    if (diagnostic.severity != Severity::Note)
        color(color_bold);
    add({diagnostic.message});
    if (diagnostic.raised_to_error)
        add({" [-Werror", diagnostic.group.empty() ? "" : ",-W",
             diagnostic.group, "]"});
    else if (!diagnostic.group.empty())
        add({" [-W", diagnostic.group, "]"});
    color(color_off);
    add({"\n"});
}

/* the columns of a terminal that the bytes before each byte of a line take */
static void columns_find(std::string_view line, List<uint32_t> &columns)
{
    static constexpr uint32_t tab = 8;
    uint32_t column = 0;
    for (const char c : line) {
        columns.push_back(column);
        const auto byte = static_cast<uint8_t>(c);
        if (c == '\t')
            column += tab - column % tab;
        else if ((byte & 0xc0) != 0x80) /* (not inside a character) */
            column++;
    }
    columns.push_back(column);
}

/* the terminal's column of the source's, which counts bytes from 1 */
static uint32_t column_of(const List<uint32_t> &columns, uint32_t column)
{
    const size_t byte = column ? column - 1 : 0;
    return columns[std::min<size_t>(byte, columns.size() - 1)];
}

/* writes `with` over `line` from `begin` to `end` */
static void marks_put(List<char> &line, uint32_t begin, uint32_t end, char with)
{
    while (line.size() < end)
        line.push_back(' ');
    for (uint32_t i = begin; i < end; i++)
        line[i] = with;
}

/* the source line, what is marked in it, and what would repair it */
void Printer::source(const Diagnostic &diagnostic)
{
    const SourceLocation &at = diagnostic.location;
    if (diagnostic.source_line.empty() || !at.line)
        return;
    List<uint32_t> columns;
    columns_find(diagnostic.source_line, columns);

    List<char> marks, repairs;
    for (const vroom::DiagnosticRange &marked : diagnostic.ranges) {
        const SourceRange &range = marked.range;
        if (range.begin.path != at.path || range.begin.line > at.line ||
            range.end_line < at.line)
            continue;
        const uint32_t begin = range.begin.line == at.line
                                   ? column_of(columns, range.begin.column)
                                   : 0;
        const uint32_t end = range.end_line == at.line
                                 ? column_of(columns, range.end_column)
                                 : columns.back();
        if (begin < end)
            marks_put(marks, begin, end, '~');
    }
    const uint32_t caret = column_of(columns, at.column);
    if (at.column)
        marks_put(marks, caret, caret + 1, '^');
    for (const vroom::DiagnosticFix &fix : diagnostic.fixes) {
        if (fix.range.begin.path != at.path ||
            fix.range.begin.line != at.line || fix.replacement.contains('\n') ||
            fix.replacement.empty())
            continue;
        const uint32_t begin = column_of(columns, fix.range.begin.column);
        if (repairs.size() > begin) /* (it would hide the one before) */
            continue;
        marks_put(repairs, begin, begin, ' ');
        repairs.append_range(fix.replacement);
    }

    static constexpr size_t number_width = 5;
    std::array<char, 24> number{};
    const int digits = snprintf(number.data(), number.size(), "%*u",
                                static_cast<int>(number_width), at.line);
    const auto width = static_cast<size_t>(digits);
    add({{number.data(), width}, " | "});
    for (size_t i = 0; i < diagnostic.source_line.size(); i++) {
        if (diagnostic.source_line[i] == '\t')
            fill(columns[i + 1] - columns[i], " ");
        else
            add({{&diagnostic.source_line[i], 1}});
    }
    add({"\n"});
    if (marks.empty())
        return;
    fill(width, " ");
    add({" | "});
    color(color_mark);
    add({{marks.data(), marks.size()}});
    color(color_off);
    add({"\n"});
    if (repairs.empty())
        return;
    fill(width, " ");
    add({" | "});
    color("\033[0;32m");
    add({{repairs.data(), repairs.size()}});
    color(color_off);
    add({"\n"});
}

void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       const Presentation &presentation, const Surface &surface,
                       common::Buffer &text)
{
    Printer printer = {.text = text, .surface = surface};
    for (const Diagnostic &diagnostic : diagnostics.all()) {
        printer.included_from(diagnostic);
        printer.message(diagnostic);
        if (presentation.source_lines)
            printer.source(diagnostic);
        for (const Diagnostic &note : diagnostic.notes) {
            printer.message(note);
            if (presentation.source_lines)
                printer.source(note);
        }
    }
}

void totals_add(const vroom::Diagnostics &diagnostics, Totals &totals)
{
    for (const Diagnostic &diagnostic : diagnostics.all()) {
        if (diagnostic.severity == Severity::Warning)
            totals.warnings++;
        else if (diagnostic.severity >= Severity::Error)
            totals.errors++;
    }
}

void totals_print(const Totals &totals, common::Buffer &text)
{
    const Surface plain;
    Printer printer = {.text = text, .surface = plain};
    if (totals.warnings) {
        printer.add(totals.warnings);
        printer.add({totals.warnings == 1 ? " warning" : " warnings"});
    }
    if (totals.warnings && totals.errors)
        printer.add({" and "});
    if (totals.errors) {
        printer.add(totals.errors);
        printer.add({totals.errors == 1 ? " error" : " errors"});
    }
    if (totals.warnings || totals.errors)
        printer.add({" generated.\n"});
}

} // namespace command::clang
