/*
 * messages.cpp: messages for people, editors and programs.
 *
 *   In file included from a.c:1:
 *   a.h:3:9: warning: unused variable 'x' [-Wunused-variable]
 *       3 |     int x;
 *         |         ^
 *
 * A command's own messages are lines, written here.  A compile's are drawn by
 * diag/'s renderers, which have every format: the records that it read them
 * from are made again, with places in the texts that came with them.
 */
#include <algorithm>
#include <array>
#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include "command/messages.h"
#include "common/region.h"
#include "common/vector.h"
#include "diag/diag.h"
#include "frontend/lex/lex.h"
#include "port/memory.h"
#include "port/path.h"
#include "vroom/kept.h"

namespace command
{

using vroom::Diagnostic;
using vroom::Severity;
using vroom::SourceLocation;

template <class T> using List = common::Owned<common::vector<T>>;

static constexpr std::string_view color_off = "\033[0m";
static constexpr std::string_view color_bold = "\033[1m";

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

    void included_from(const Diagnostic &diagnostic);
    void message(const Diagnostic &diagnostic);
    void whole(const Diagnostic &diagnostic); /* with its notes */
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
    if (at.path.empty() && !diagnostic.is_of_source) {
        add({surface.program, ": "});
    } else if (at.path.empty()) {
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

void Printer::whole(const Diagnostic &diagnostic)
{
    /* (-verify's: clang writes its lists so, and tests of tests read them) */
    if (diagnostic.id == "expected-diagnostics") {
        add({"error: ", diagnostic.message, "\n"});
        for (const Diagnostic &note : diagnostic.notes)
            add({note.message, "\n"});
        return;
    }
    message(diagnostic);
    for (const Diagnostic &note : diagnostic.notes)
        message(note);
}

void messages_print(const vroom::Diagnostics &diagnostics,
                    const Surface &surface, common::Buffer &text)
{
    Printer printer = {.text = text, .surface = surface};
    for (const Diagnostic &diagnostic : diagnostics.all()) {
        printer.included_from(diagnostic);
        printer.whole(diagnostic);
    }
}

/* ---- the texts as diag/ has a unit's files ---- */

namespace
{
/* a text's bytes with zeros behind them, and its tokens when there is color */
class Text
{
  public:
    Text() = default;
    Text(const Text &) = delete;
    Text &operator=(const Text &) = delete;

    void open(std::string_view path, std::string_view bytes, bool is_lost,
              bool with_tokens)
    {
        path_text.append_range(path);
        path_text.push_back(0);
        padded.append_range(bytes);
        /* (a place may be behind a line's last byte) */
        if (bytes.empty() || bytes.back() != '\n')
            padded.push_back('\n');
        padded.resize(padded.size() + padding);
        file.path = path_text.data();
        file.src = padded.data();
        file.size = padded.size() - padding;
        file.text_lost = is_lost;
        if (with_tokens && !is_lost)
            tokens_read();
    }
    lex::File file = {};
    uint32_t base = 0; /* the location of its first byte */

  private:
    static constexpr uint32_t padding = 256;

    void tokens_read()
    {
        List<char> scratch;
        scratch.resize(
            static_cast<uint32_t>(lex::scratch_size(file.size) + padding));
        tokens.resize(file.size + 2);
        /* (a name must not point into a text that goes away) */
        const int before = lex::identifiers_not_interned;
        lex::identifiers_not_interned = 1;
        file.ntok =
            lex::tokenize(file.src, file.size, tokens.data(), scratch.data());
        lex::identifiers_not_interned = before;
        file.tok = tokens.data();
    }

    List<char> path_text, padded;
    List<lex::Token> tokens;
};

/* a place that a message names: what the lines around it are counted from */
struct Known {
    uint32_t text = 0, location = 0;
    SourceLocation at;
};

/* what diag/ asks of the locations (diag::SourceMap) */
class Texts
{
  public:
    /* `root`: the directory that relative paths are shown from; empty: they
       are shown as they are */
    Texts(const vroom::Diagnostics &from, bool with_tokens,
          std::string_view root)
        : diagnostics(from), lexes(with_tokens), directory(root)
    {
        for (const vroom::DiagnosticSource &source : from.sources())
            text_add(source.path, source.text, source.is_lost);
    }
    Texts(const Texts &) = delete;
    Texts &operator=(const Texts &) = delete;

    /* one without a text has its line for one */
    uint32_t location(const Diagnostic &diagnostic)
    {
        const SourceLocation &at = diagnostic.location;
        if (at.path.empty())
            return UINT32_MAX;
        if (at.source)
            return location(at, at.offset);
        const std::string_view line = diagnostic.source_line.value_or("");
        const uint32_t base = text_add(at.path, line, false).base;
        const uint32_t column = at.column ? at.column - 1 : 0;
        const uint32_t made =
            base +
            std::min<uint32_t>(column, static_cast<uint32_t>(line.size()));
        SourceLocation shown = at;
        shown.line = std::max(at.line, 1u);
        shown.column = std::max(at.column, 1u);
        known_add({.text = texts.size() - 1, .location = made, .at = shown});
        return made;
    }
    /* `offset` in the text of `at`; UINT32_MAX: it has none */
    uint32_t location(const SourceLocation &at, uint32_t offset)
    {
        if (!at.source || at.source > texts.size())
            return UINT32_MAX;
        const uint32_t made = texts[at.source - 1]->base + offset;
        if (offset == at.offset)
            known_add({.text = at.source - 1, .location = made, .at = at});
        return made;
    }

    static const diag::SourceMap map;

  private:
    Text &text_add(std::string_view path, std::string_view bytes, bool is_lost)
    {
        Text &text = kept.add();
        text.open(path, bytes, is_lost, lexes);
        text.base = next;
        next += text.file.size + 1;
        texts.push_back(&text);
        return text;
    }
    /* the number of the text that `at` is in; as many as there are: none */
    uint32_t find(uint32_t at) const
    {
        if (at == UINT32_MAX || at < first || texts.empty())
            return texts.size();
        uint32_t from = 0, to = texts.size(); /* from's base <= at < to's */
        while (to - from > 1) {
            const uint32_t middle = from + (to - from) / 2;
            if (texts[middle]->base <= at)
                from = middle;
            else
                to = middle;
        }
        return from;
    }
    /* the first known place behind `location` */
    uint32_t known_after(uint32_t location) const
    {
        uint32_t from = 0, to = known.size();
        while (from < to) {
            const uint32_t middle = from + (to - from) / 2;
            if (known[middle].location <= location)
                from = middle + 1;
            else
                to = middle;
        }
        return from;
    }
    void known_add(const Known &one)
    {
        const uint32_t at = known_after(one.location);
        if (at && known[at - 1].location == one.location)
            return;
        known.insert(known.begin() + at, one);
    }

    static const Texts &self(const void *context)
    {
        return *static_cast<const Texts *>(context);
    }
    static bool file(const void *context, uint32_t location,
                     diag::SourceFile *file);
    static uint32_t line(const void *context, uint32_t location);
    static bool place(const void *context, uint32_t location, const char **name,
                      uint32_t *name_length, uint32_t *line, uint32_t *column);
    static bool is_in_system_header(const void *context, uint32_t location);
    static uint32_t token_end(const void *context, uint32_t location);
    static bool is_in_macro_name(const void * /*context*/, uint32_t /*begin*/,
                                 uint32_t /*end*/)
    {
        return false; /* (such a repair is no record's) */
    }
    static void notes_adjust(void * /*context*/, diag::Record * /*top*/,
                             diag::Record * /*record*/)
    {
        /* (the notes are there) */
    }

    static constexpr uint32_t first = 1; /* (0 is no location) */
    const vroom::Diagnostics &diagnostics;
    bool lexes;
    std::string_view directory;
    mutable vroom::Storage paths; /* those that `directory` was put before */
    uint32_t next = first;
    vroom::Kept<Text> kept;
    List<Text *> texts; /* of them, by number */
    List<Known> known;  /* by location, one of each */
};
} // namespace

const diag::SourceMap Texts::map = {.file = file,
                                    .line = line,
                                    .place = place,
                                    .is_in_system_header = is_in_system_header,
                                    .token_end = token_end,
                                    .is_in_macro_name = is_in_macro_name,
                                    .expansion_notes_adjust = notes_adjust};

bool Texts::file(const void *context, uint32_t location, diag::SourceFile *file)
{
    const Texts &all = self(context);
    const uint32_t number = all.find(location);
    if (number == all.texts.size())
        return false;
    const Text &text = *all.texts[number];
    *file = {.lex_file = &text.file,
             .location_base = text.base,
             .index = number,
             .included_from = 0,
             .pragma_state = 0,
             .is_system = false};
    const auto sources = all.diagnostics.sources();
    if (number < sources.size()) {
        const vroom::DiagnosticSource &source = sources[number];
        const SourceLocation &from = source.included_from;
        file->is_system = source.is_system;
        if (from.source)
            file->included_from =
                all.texts[from.source - 1]->base + from.offset;
    }
    return true;
}

bool Texts::place(const void *context, uint32_t location, const char **name,
                  uint32_t *name_length, uint32_t *line, uint32_t *column)
{
    const Texts &all = self(context);
    const uint32_t number = all.find(location);
    if (number == all.texts.size())
        return false;
    const Text &text = *all.texts[number];
    const uint32_t offset = std::min(location - text.base, text.file.size);
    uint32_t begin = offset;
    while (begin && text.file.src[begin - 1] != '\n')
        begin--;
    *column = offset - begin + 1;

    /* (#line: counted from a place in the same line, from the nearest above
       whose line is known, or from one below) */
    uint32_t end = offset;
    while (end < text.file.size && text.file.src[end] != '\n')
        end++;
    const uint32_t after = all.known_after(location);
    const Known *nearest = nullptr;
    if (after && all.known[after - 1].text == number)
        nearest = &all.known[after - 1];
    const bool is_above_line = nearest && nearest->location - text.base < begin;
    if (after < all.known.size() && all.known[after].text == number &&
        (!nearest ||
         (is_above_line && all.known[after].location - text.base <= end)))
        nearest = &all.known[after];
    SourceLocation from = {
        .path = text.file.path, .line = 1, .column = 1, .offset = 0};
    if (nearest) {
        from = nearest->at;
        from.offset = nearest->location - text.base;
    }
    const auto sources = all.diagnostics.sources();
    for (const vroom::DiagnosticSource &source : sources) {
        const SourceLocation &include = source.included_from;
        if (include.source == number + 1 && include.offset >= begin &&
            include.offset <= end)
            from = include;
    }
    const char *bytes = text.file.src;
    *line = from.line;
    if (from.offset <= offset)
        *line += static_cast<uint32_t>(std::count<const char *>(
            bytes + from.offset, bytes + offset, '\n'));
    else
        *line -=
            std::min(*line, static_cast<uint32_t>(std::count<const char *>(
                                bytes + offset, bytes + from.offset, '\n')));
    if (offset == from.offset && (nearest || from.source))
        *column = from.column;
    if (!all.directory.empty() && !from.path.empty() && from.path[0] != '<' &&
        !port::path_is_absolute(from.path.data())) {
        while (from.path.starts_with("./"))
            from.path.remove_prefix(2);
        from.path = all.paths.text_join({all.directory, "/", from.path});
    }
    *name = from.path.data();
    *name_length = static_cast<uint32_t>(from.path.size());
    return true;
}

uint32_t Texts::line(const void *context, uint32_t location)
{
    const char *name = nullptr;
    uint32_t length = 0, line = 0, column = 0;
    (void)place(context, location, &name, &length, &line, &column);
    return line;
}

bool Texts::is_in_system_header(const void *context, uint32_t location)
{
    diag::SourceFile found{};
    return file(context, location, &found) && found.is_system;
}

uint32_t Texts::token_end(const void *context, uint32_t location)
{
    const Texts &all = self(context);
    const uint32_t number = all.find(location);
    if (number == all.texts.size())
        return location;
    const Text &text = *all.texts[number];
    const uint32_t offset = location - text.base;
    for (uint32_t i = 0; i < text.file.ntok; i++) {
        const lex::Token &token = text.file.tok[i];
        if (token.off <= offset && offset < token.off + token.len)
            return text.base + token.off + token.len;
    }
    return location + (offset < text.file.size);
}

/* ---- the records ---- */

static int level_of(Severity severity)
{
    switch (severity) {
    case Severity::Note:
        return diag::LevelNote;
    case Severity::Remark:
        return diag::LevelRemark;
    case Severity::Warning:
        return diag::LevelWarning;
    case Severity::Fatal:
        return diag::LevelFatal;
    case Severity::Error:
        break;
    }
    return diag::LevelError;
}

static int applicability_of(vroom::Applicability given)
{
    switch (given) {
    case vroom::Applicability::Certain:
        return diag::ApplicabilityMachine;
    case vroom::Applicability::Maybe:
        return diag::ApplicabilityMaybe;
    case vroom::Applicability::HasPlaceholders:
        return diag::ApplicabilityPlaceholder;
    case vroom::Applicability::Unknown:
        break;
    }
    return diag::ApplicabilityUnspecified;
}

/* (the library's strings have a NUL behind them) */
static const char *text_or_null(std::string_view text)
{
    return text.empty() ? nullptr : text.data();
}

static diag::Record *record_make(const Diagnostic &diagnostic,
                                 diag::Engine &engine, Texts &texts)
{
    diag::Record *record = diag::record_text_begin(
        &engine, level_of(diagnostic.severity), texts.location(diagnostic),
        diagnostic.message.data(), diagnostic.message.size(),
        text_or_null(diagnostic.group));
    record->id = text_or_null(diagnostic.id);
    record->help = text_or_null(diagnostic.help);
    record->art = text_or_null(diagnostic.drawing);
    record->label = text_or_null(diagnostic.label);
    record->werror = diagnostic.raised_to_error;
    record->compares_types = diagnostic.compares_types;
    record->no_snippet = !diagnostic.source_line && !diagnostic.location.source;
    for (const vroom::DiagnosticRange &marked : diagnostic.ranges) {
        const vroom::SourceRange &range = marked.range;
        const uint32_t begin = texts.location(range.begin, range.begin.offset);
        if (begin != UINT32_MAX && range.end_offset >= range.begin.offset)
            diag::record_label_add(&engine, record, begin,
                                   begin +
                                       (range.end_offset - range.begin.offset),
                                   text_or_null(marked.label));
    }
    for (const vroom::DiagnosticFix &fix : diagnostic.fixes) {
        const uint32_t begin =
            texts.location(fix.range.begin, fix.range.begin.offset);
        if (begin != UINT32_MAX &&
            fix.range.end_offset >= fix.range.begin.offset)
            diag::record_fixit_add(
                &engine, record, begin,
                begin + (fix.range.end_offset - fix.range.begin.offset),
                fix.replacement.data(), applicability_of(fix.applicability));
    }
    return record;
}

static int format_of(DiagnosticFormat format)
{
    switch (format) {
    case DiagnosticFormat::Json:
        return diag::FormatJson;
    case DiagnosticFormat::Sarif:
        return diag::FormatSarif;
    case DiagnosticFormat::Text:
        break;
    }
    return diag::FormatText;
}

static int style_of(DiagnosticStyle style)
{
    switch (style) {
    case DiagnosticStyle::Clang:
        return diag::StyleClang;
    case DiagnosticStyle::Narrated:
        return diag::StyleNarrated;
    case DiagnosticStyle::Vroom:
        break;
    }
    return diag::StyleVcc;
}

void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       const MessageOrigin &origin,
                       const Presentation &presentation, const Surface &surface,
                       common::Buffer &text)
{
    diagnostics_print(diagnostics, diagnostics.all(), origin, presentation,
                      surface, text);
}

void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       common::VspanRange<const Diagnostic> shown,
                       const MessageOrigin &origin,
                       const Presentation &presentation, const Surface &surface,
                       common::Buffer &text)
{
    const bool is_text = presentation.format == DiagnosticFormat::Text;
    if (shown.empty() && presentation.sarif_path.empty() &&
        presentation.html_path.empty() &&
        presentation.format != DiagnosticFormat::Sarif)
        return;
    vroom::Storage storage;
    List<char *> words;
    for (const std::string_view word : origin.words)
        /* const_cast: argv's type; only read */
        words.push_back(const_cast<char *>(storage.text_copy(word).data()));
    const diag::Options options = {
        .main = storage.text_copy(origin.source).data(),
        .cwd = storage.text_copy(origin.directory).data(),
        .output = &text,
        .cxx = origin.cxx_keywords,
        .c23 = origin.c23_keywords,
        .diag_color = surface.color ? 1 : -1,
        .diag_noflag = !presentation.groups,
        .diag_nocaret = !presentation.source_lines,
        .diag_nolocation = !presentation.locations,
        .diag_nocolumn = !presentation.columns,
        .diag_nolinenumbers = !presentation.line_numbers,
        .diag_nofixits = !presentation.fixes_drawn,
        .diag_show_id = presentation.ids,
        .diag_format = format_of(presentation.format),
        .diag_style = style_of(presentation.style),
        .diag_unicode = presentation.characters == DrawingCharacters::Unicode,
        .diag_parseable = presentation.fixes_as_lines,
        .diag_patch = presentation.fixes_as_patch,
        .fix_apply = presentation.fixes_applied,
        .sarif_file = text_or_null(presentation.sarif_path),
        .html_file = text_or_null(presentation.html_path),
        .argv = words.data(),
        .argc = static_cast<int>(words.size()),
        .fatal_continue = true};
    /* (address space: what is not used costs nothing) */
    static constexpr size_t records_most = size_t{1} << 30;
    void *place = port::memory_map(records_most);
    common::Region memory = {};
    common::region_init(&memory, place, records_most,
                        "too many diagnostics to print");
    /* (a SARIF region ends where its token does) */
    Texts texts(diagnostics,
                surface.color || !is_text || !presentation.sarif_path.empty() ||
                    !presentation.html_path.empty(),
                presentation.whole_paths ? origin.directory
                                         : std::string_view());
    diag::Engine engine{};
    diag::engine_open(&engine, &options, &Texts::map, &texts, &memory);
    Printer printer = {.text = text, .surface = surface};
    for (const Diagnostic &diagnostic : shown) {
        if (is_text && diagnostic.location.path.empty() &&
            !diagnostic.is_of_source) {
            diag::pending_text_flush(&engine);
            printer.whole(diagnostic);
            continue;
        }
        diag::Record *record = record_make(diagnostic, engine, texts);
        for (const Diagnostic &note : diagnostic.notes)
            diag::record_note_append(record, record_make(note, engine, texts));
        diag::record_emit(&engine, record);
    }
    diag::finish(&engine);
    port::memory_unmap(place, records_most);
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

} // namespace command
