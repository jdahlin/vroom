/* diagnostic-collect.cpp: a job's messages (diagnostic-collect.h). */
#include "diagnostic-collect.h"

#include <array>
#include <optional>
#include <string.h>

#include "common/vector.h"
#include "frontend/lex/lex.h"

namespace vroom
{

template <class T> using List = common::Owned<common::vector<T>>;

/* ---- records ---- */

static std::string_view text_of(const char *text)
{
    return text ? std::string_view(text) : std::string_view();
}

static Severity severity_of(uint8_t level)
{
    switch (level) {
    case diag::LevelNote:
        return Severity::Note;
    case diag::LevelRemark:
        return Severity::Remark;
    case diag::LevelWarning:
        return Severity::Warning;
    case diag::LevelFatal:
        return Severity::Fatal;
    default:
        return Severity::Error;
    }
}

namespace
{
/* one engine's locations in words */
class Places
{
  public:
    explicit Places(const diag::Engine &from) : engine(from)
    {
    }

    /* an empty path: it is in no file */
    SourceLocation location(uint32_t at) const
    {
        const char *name = nullptr;
        uint32_t length = 0, line = 0, column = 0;
        if (at == UINT32_MAX ||
            !engine.source->place(engine.source_context, at, &name, &length,
                                  &line, &column))
            return {};
        return {.path = {name, length}, .line = line, .column = column};
    }

    SourceRange range(uint32_t begin, uint32_t end) const
    {
        const SourceLocation to = location(end);
        return {.begin = location(begin),
                .end_line = to.line,
                .end_column = to.column};
    }

    std::optional<diag::SourceFile> file(uint32_t at) const
    {
        diag::SourceFile found = {};
        if (at == UINT32_MAX ||
            !engine.source->file(engine.source_context, at, &found))
            return std::nullopt;
        return found;
    }

    /* the text of the line that `at` is in */
    static std::string_view source_line(const diag::SourceFile &file,
                                        uint32_t at)
    {
        const lex::File *lexed = file.lex_file;
        if (!lexed || lexed->text_lost || at < file.location_base ||
            at - file.location_base > lexed->size)
            return {};
        uint32_t begin = at - file.location_base, end = begin;
        while (begin && lexed->src[begin - 1] != '\n')
            begin--;
        while (end < lexed->size && lexed->src[end] != '\n')
            end++;
        if (end > begin && lexed->src[end - 1] == '\r')
            end--;
        return {lexed->src + begin, end - begin};
    }

    void includes_add(const diag::SourceFile &file,
                      List<SourceLocation> &chain) const
    {
        static constexpr uint32_t most = 256;
        uint32_t from = file.included_from;
        while (from && chain.size() < most) {
            const SourceLocation at = location(from);
            const std::optional<diag::SourceFile> above = this->file(from);
            if (at.path.empty() || !above)
                break;
            chain.push_back(at);
            from = above->included_from;
        }
    }

  private:
    const diag::Engine &engine;
};
} // namespace

/* gives `record` to `to`, with `notes` */
static void record_give(const Places &places, const diag::Record &record,
                        common::VspanRange<const Diagnostic> notes,
                        Storage &storage, Diagnostic &to)
{
    to = {.severity = severity_of(record.level),
          .id = text_of(record.id),
          .message = text_of(record.msg),
          .group = text_of(record.flag),
          .raised_to_error = record.werror != 0,
          .location = places.location(record.loc),
          .help = text_of(record.help),
          .notes = notes};
    if (to.location.path.empty())
        return;
    if (record.no_snippet) {
        /* (only the file is known) */
        to.location.line = to.location.column = 0;
        return;
    }
    if (const auto file = places.file(record.loc)) {
        List<SourceLocation> chain;
        places.includes_add(*file, chain);
        to.included_from = storage.array_copy<SourceLocation>(chain);
        to.source_line = Places::source_line(*file, record.loc);
    }
    List<DiagnosticRange> ranges;
    for (uint32_t i = 0; i < record.nspan; i++)
        ranges.push_back(
            {.range = places.range(record.span[i].b, record.span[i].e),
             .label = text_of(record.span[i].label)});
    to.ranges = storage.array_copy<DiagnosticRange>(ranges);
    List<DiagnosticFix> fixes;
    for (uint32_t i = 0; i < record.nfix; i++)
        fixes.push_back(
            {.range = places.range(record.fix[i].b, record.fix[i].e),
             .replacement = text_of(record.fix[i].s)});
    to.fixes = storage.array_copy<DiagnosticFix>(fixes);
}

void records_collect(const diag::Engine &engine, Diagnostics &diagnostics)
{
    const Places places(engine);
    for (const diag::Record *record = engine.head; record;
         record = record->next) {
        if (record->dup)
            continue;
        Storage storage;
        List<Diagnostic> notes;
        for (const diag::Record *note = record->kids; note; note = note->next) {
            Diagnostic one;
            record_give(places, *note, {}, storage, one);
            notes.push_back(one);
        }
        Diagnostic whole;
        record_give(places, *record, notes, storage, whole);
        diagnostics.add(whole);
    }
    if (engine.closing_note)
        diagnostics.add(
            {.severity = Severity::Note, .message = engine.closing_note});
}

/* ---- text ---- */

struct LineStart {
    std::string_view word;
    Severity severity = Severity::Error;
    std::string_view id;
};
static constexpr auto line_starts = std::to_array<LineStart>({
    {.word = "fatal error: ", .severity = Severity::Fatal},
    {.word = "internal error: ",
     .severity = Severity::Fatal,
     .id = "vroom-internal-error"},
    {.word = "error: ", .severity = Severity::Error},
    {.word = "warning: ", .severity = Severity::Warning},
    {.word = "note: ", .severity = Severity::Note},
});

/* the severity that `line` begins with, taken off it; null: with none */
static const LineStart *start_take(std::string_view &line)
{
    for (const LineStart &start : line_starts)
        if (line.starts_with(start.word)) {
            line.remove_prefix(start.word.size());
            return &start;
        }
    return nullptr;
}

/* a ":NUMBER" at the end of `text`, taken off it; 0: there is none */
static uint32_t number_take(std::string_view &text)
{
    const size_t colon = text.rfind(':');
    if (colon == text.npos || colon + 1 == text.size())
        return 0;
    uint32_t value = 0;
    for (size_t i = colon + 1; i < text.size(); i++) {
        if (text[i] < '0' || text[i] > '9')
            return 0;
        value = value * 10 + static_cast<uint32_t>(text[i] - '0');
    }
    text.remove_suffix(text.size() - colon);
    return value;
}

/* "FILE:LINE:COLUMN: error: ..." */
static bool located_read(std::string_view line, Diagnostic &found)
{
    for (const LineStart &start : line_starts) {
        const size_t at = line.find(start.word);
        if (at == line.npos || at < 2 || line[at - 1] != ' ' ||
            line[at - 2] != ':')
            continue;
        std::string_view place = line;
        place.remove_suffix(line.size() - (at - 2));
        const uint32_t column = number_take(place);
        const uint32_t number = number_take(place);
        if (!column || !number || place.empty())
            continue;
        line.remove_prefix(at + start.word.size());
        found = {.severity = start.severity,
                 .message = line,
                 .location = {.path = place, .line = number, .column = column}};
        return true;
    }
    return false;
}

/* blanks and marks alone, as under a source line */
static bool is_underline(std::string_view line)
{
    return line.contains('^') && line.find_first_not_of(" \t^~") == line.npos;
}

static Diagnostic line_read(std::string_view line)
{
    Diagnostic found;
    if (located_read(line, found))
        return found;
    std::string_view rest = line;
    for (const std::string_view program : {"vcc: ", "v++: ", "clang: "})
        if (rest.starts_with(program))
            rest.remove_prefix(program.size());
    if (const LineStart *start = start_take(rest))
        return {.severity = start->severity, .id = start->id, .message = rest};
    return {.severity = Severity::Remark, .message = line};
}

void text_collect(std::string_view text, Diagnostics &diagnostics)
{
    std::optional<Diagnostic> last; /* waits for its source line and notes */
    List<Diagnostic> notes;
    while (!text.empty()) {
        std::string_view line = text;
        const size_t end = text.find('\n');
        if (end != text.npos)
            line.remove_suffix(text.size() - end);
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        if (line.empty())
            continue;

        const Diagnostic next = line_read(line);
        if (last && next.severity == Severity::Remark) {
            Diagnostic &above = notes.empty() ? *last : notes.back();
            if (is_underline(line))
                continue;
            if (above.location.line && above.source_line.empty()) {
                above.source_line = line;
                continue;
            }
        }
        if (last && next.severity == Severity::Note) {
            notes.push_back(next);
            continue;
        }
        if (last) {
            last->notes = notes;
            diagnostics.add(*last);
        }
        last = next;
        notes.clear();
    }
    if (!last)
        return;
    last->notes = notes;
    diagnostics.add(*last);
}

/* a linker's line, or null when it goes on with the message before */
static const LineStart *linker_start_take(std::string_view &line)
{
    /* (their names for themselves) */
    for (const std::string_view program :
         {"vld: ", "vlink: ", "link: ", "wasm-ld: "}) {
        if (!line.starts_with(program))
            continue;
        std::string_view rest = line;
        rest.remove_prefix(program.size());
        const LineStart *start = start_take(rest);
        if (start)
            line = rest;
        return start;
    }
    return start_take(line);
}

void linker_text_collect(std::string_view text, Diagnostics &diagnostics)
{
    static constexpr std::string_view mark = ">>> ";
    Diagnostic last;
    bool has_last = false;
    List<Diagnostic> notes;
    while (!text.empty()) {
        std::string_view line = text;
        const size_t end = text.find('\n');
        if (end != text.npos)
            line.remove_suffix(text.size() - end);
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        if (line.empty())
            continue;
        const LineStart *start = linker_start_take(line);
        if (!start && has_last) {
            if (line.starts_with(mark))
                line.remove_prefix(mark.size());
            notes.push_back({.severity = Severity::Note, .message = line});
            continue;
        }
        if (has_last) {
            last.notes = notes;
            diagnostics.add(last);
        }
        last = {.severity = start ? start->severity : Severity::Remark,
                .id = "linker",
                .message = line};
        has_last = true;
        notes.clear();
    }
    if (!has_last)
        return;
    last.notes = notes;
    diagnostics.add(last);
}

} // namespace vroom
