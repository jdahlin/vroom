/* diagnostic-collect.cpp: a job's messages (diagnostic-collect.h). */
#include "diagnostic-collect.h"

#include <array>
#include <optional>
#include <string.h>

#include "common/vector.h"
#include "frontend/lex/lex.h"

namespace vroom
{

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

/* ---- messages ---- */

Severity severity_of(common::MessageLevel level)
{
    switch (level) {
    case common::MessageLevel::Note:
        return Severity::Note;
    case common::MessageLevel::Remark:
        return Severity::Remark;
    case common::MessageLevel::Warning:
        return Severity::Warning;
    case common::MessageLevel::Error:
        break;
    case common::MessageLevel::Fatal:
        return Severity::Fatal;
    }
    return Severity::Error;
}

/* the first line of `text`, which begins behind it then */
static std::string_view line_take(std::string_view &text)
{
    std::string_view line = text;
    const size_t end = text.find('\n');
    if (end != text.npos)
        line.remove_suffix(text.size() - end);
    text.remove_prefix(end == text.npos ? text.size() : end + 1);
    return line;
}

void MessageCollector::take(void *context, const common::Message &message)
{
    static constexpr std::string_view mark = ">>> "; /* a linker's */
    auto &all = *static_cast<MessageCollector *>(context);
    const port::Lock lock(all.mutex);
    Storage &storage = all.storage;
    std::string_view rest = message.text;
    all.heard.push_back(
        {.severity = severity_of(message.level),
         .id = message.id.empty() ? all.id : storage.text_copy(message.id),
         .message = storage.text_copy(line_take(rest)),
         .location = {.path = storage.text_copy(message.path),
                      .line = message.line,
                      .column = message.column},
         .source_line = storage.text_copy(message.source_line)});
    while (!rest.empty()) {
        std::string_view line = line_take(rest);
        if (line.starts_with(mark))
            line.remove_prefix(mark.size());
        if (!line.empty())
            all.heard.push_back({.severity = Severity::Note,
                                 .message = storage.text_copy(line)});
    }
}

void MessageCollector::give(Diagnostics &diagnostics) const
{
    for (uint32_t i = 0; i < heard.size();) {
        Diagnostic whole = heard[i++];
        const uint32_t first = i;
        while (i < heard.size() && heard[i].severity == Severity::Note)
            i++;
        whole.notes = {heard.data() + first, heard.data() + i};
        diagnostics.add(whole);
    }
}

} // namespace vroom
