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
/* one engine's locations in words, and the texts that they are in */
class Places
{
  public:
    Places(const diag::Engine &from, Diagnostics &to) : engine(from), all(to)
    {
    }

    /* an empty path: it is in no file */
    SourceLocation location(uint32_t at)
    {
        const char *name = nullptr;
        uint32_t length = 0, line = 0, column = 0;
        if (at == UINT32_MAX ||
            !engine.source->place(engine.source_context, at, &name, &length,
                                  &line, &column))
            return {};
        SourceLocation made = {
            .path = {name, length}, .line = line, .column = column};
        if (const std::optional<diag::SourceFile> in = file(at)) {
            made.source = source_number(*in);
            made.offset = at - in->location_base;
        }
        return made;
    }

    SourceRange range(uint32_t begin, uint32_t end)
    {
        const SourceLocation to = location(end);
        return {.begin = location(begin),
                .end_line = to.line,
                .end_column = to.column,
                .end_offset = to.offset};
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
    static std::optional<std::string_view>
    source_line(const diag::SourceFile &file, uint32_t at)
    {
        const lex::File *lexed = file.lex_file;
        if (!lexed || lexed->text_lost || at < file.location_base ||
            at - file.location_base > lexed->size)
            return std::nullopt;
        uint32_t begin = at - file.location_base, end = begin;
        while (begin && lexed->src[begin - 1] != '\n')
            begin--;
        while (end < lexed->size && lexed->src[end] != '\n')
            end++;
        if (end > begin && lexed->src[end - 1] == '\r')
            end--;
        return std::string_view(lexed->src + begin, end - begin);
    }

    void includes_add(const diag::SourceFile &file, List<SourceLocation> &chain)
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
    /* (few files have messages: looked for one by one) */
    uint32_t source_number(const diag::SourceFile &file)
    {
        for (uint32_t i = 0; i < bases.size(); i++)
            if (bases[i] == file.location_base)
                return numbers[i];
        /* (the file that includes it first, which may add more) */
        const uint32_t place = bases.size();
        bases.push_back(file.location_base);
        numbers.push_back(0);
        DiagnosticSource source = {.is_system = file.is_system};
        if (const lex::File *lexed = file.lex_file; lexed && lexed->src) {
            if (lexed->path)
                source.path = lexed->path;
            source.text = {lexed->src, lexed->size};
            source.is_lost = lexed->text_lost;
        }
        if (file.included_from)
            source.included_from = location(file.included_from);
        const uint32_t number = all.source_add(source);
        numbers[place] = number;
        return number;
    }

    const diag::Engine &engine;
    Diagnostics &all;
    List<uint32_t> bases, numbers; /* by the files that were added */
};
} // namespace

static Applicability applicability_of(uint8_t given)
{
    switch (given) {
    case diag::ApplicabilityMachine:
        return Applicability::Certain;
    case diag::ApplicabilityMaybe:
        return Applicability::Maybe;
    case diag::ApplicabilityPlaceholder:
        return Applicability::HasPlaceholders;
    default:
        return Applicability::Unknown;
    }
}

/* gives `record` to `to`, with `notes` */
static void record_give(Places &places, const diag::Record &record,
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
          .drawing = text_of(record.art),
          .label = text_of(record.label),
          .compares_types = record.compares_types != 0,
          .notes = notes};
    if (to.location.path.empty()) {
        to.is_of_source = true;
        return;
    }
    if (record.no_snippet) {
        /* (only the file is known) */
        to.location.line = to.location.column = 0;
        to.location.source = to.location.offset = 0;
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
             .replacement = text_of(record.fix[i].s),
             .applicability = applicability_of(record.fix[i].app)});
    to.fixes = storage.array_copy<DiagnosticFix>(fixes);
}

void records_collect(const diag::Engine &engine, Diagnostics &diagnostics)
{
    Places places(engine, diagnostics);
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
        diagnostics.closing_note_set(engine.closing_note);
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
    std::optional<std::string_view> source_line;
    if (message.source_line)
        source_line = storage.text_copy(*message.source_line);
    Severity severity = severity_of(message.level);
    if (severity == Severity::Warning && all.warnings_refused)
        severity = Severity::Error;
    all.error_heard = all.error_heard || severity == Severity::Error;
    all.heard.push_back(
        {.severity = severity,
         .id = message.id.empty() ? all.id : storage.text_copy(message.id),
         .message = storage.text_copy(line_take(rest)),
         .location = {.path = storage.text_copy(message.path),
                      .line = message.line,
                      .column = message.column},
         .source_line = source_line,
         .is_of_source = message.path.empty() && all.about_source});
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
