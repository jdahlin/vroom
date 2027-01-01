/* clang's -verify: the unit's diagnostics against what the comments of its
 * files expect, `expected-error@+1 2 {{text}}` and its like, as clang's
 * VerifyDiagnosticConsumer reads them. */
module;

#include <algorithm>
#include <array>
#include <ctype.h>
#include <string_view>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include "common/attributes.h"
#include "common/regular-expression.h"
#include "port/file.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

namespace
{

/* std::string_view::substr without its exception (no C++ library is linked) */
std::string_view part_of(std::string_view text, size_t at,
                         size_t length = std::string_view::npos)
{
    at = std::min(at, text.size());
    return {text.data() + at, std::min(length, text.size() - at)};
}

enum class Severity : uint8_t { Error, Warning, Remark, Note };
constexpr std::array severity_names = {"error", "warning", "remark", "note"};

/* a place of a diagnostic or a directive */
struct Place {
    const lex::File *file = nullptr;
    const char *name = nullptr;
    uint32_t line = 0; /* presumed (#line) */
};

struct Seen {
    Severity severity;
    Place place;
    std::string_view text;
    bool taken = false;
};

struct Directive {
    Severity severity = Severity::Error;
    bool regular_expression = false;
    bool any_file = false, any_line = false;
    std::string_view spelling; /* expected-error-re */
    std::string_view text;
    std::string_view marker; /* #name: the place is the marker's */
    uint32_t least = 1, most = 1;
    uint32_t at = 0; /* the comment's location */
    Place written, place;
};

struct Marker {
    std::string_view name;
    uint32_t at = 0;
    uint32_t again = 0; /* a later one of the name (0: none) */
    bool ambiguous_reported = false;
};

enum class Status : uint8_t { NoDirectives, NoDiagnostics, Directives };

/* what clang's ParseHelper reads a comment with: `next` the text not read
   yet, [begin, end) the last match */
struct Reader {
    std::string_view text;
    size_t next = 0, begin = 0, end = 0;

    bool done() const
    {
        return next >= text.size();
    }
    void advance()
    {
        next = end;
    }
    std::string_view match() const
    {
        return part_of(text, begin, end - begin);
    }
    bool at(std::string_view what)
    {
        begin = next;
        end = next + what.size();
        return part_of(text, next).starts_with(what);
    }
    static bool is_digit(char c)
    {
        return c >= '0' && c <= '9';
    }
    static bool is_word(char c)
    {
        return isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
    }
    bool at_number(uint32_t *value)
    {
        begin = end = next;
        uint32_t n = 0;
        while (end < text.size() && is_digit(text[end]))
            n = n * 10 + static_cast<uint32_t>(text[end++] - '0');
        if (end == next)
            return false;
        *value = n;
        return true;
    }
    bool at_marker()
    {
        begin = end = next;
        if (done() || text[next] != '#')
            return false;
        end++;
        while (end < text.size() && is_word(text[end]))
            end++;
        return end > begin + 1;
    }
    /* `begin` begins a word, or the comment's text */
    bool at_word_start() const
    {
        if (!begin || isspace(static_cast<unsigned char>(text[begin - 1])))
            return true;
        return begin > 1 && text[begin - 2] == '/' &&
               (text[begin - 1] == '/' || text[begin - 1] == '*');
    }
    /* the next `what` that begins a word */
    bool find_word(std::string_view what)
    {
        for (; next < text.size(); next = end) {
            begin = text.find(what, next);
            if (begin == std::string_view::npos)
                return false;
            end = begin + what.size();
            if (at_word_start())
                return true;
        }
        return false;
    }
    /* the next word that begins with `prefix`, or with a letter, without the
       digits and dashes it ends in */
    bool find_directive(std::string_view prefix)
    {
        for (; next < text.size(); next = end) {
            begin = next;
            if (!prefix.empty())
                begin = text.find(prefix, next);
            else
                while (begin < text.size() &&
                       !isalpha(static_cast<unsigned char>(text[begin])))
                    begin++;
            if (begin >= text.size())
                return false;
            end = begin + (prefix.empty() ? 1 : prefix.size());
            if (!at_word_start())
                continue;
            while (end < text.size() && is_word(text[end]))
                end++;
            while (is_digit(text[end - 1]) || text[end - 1] == '-')
                end--;
            return true;
        }
        return false;
    }
    /* the close brace of what the open one before `next` began */
    bool find_close(std::string_view open, std::string_view close)
    {
        unsigned depth = 1;
        for (begin = next; begin < text.size();) {
            const std::string_view rest = part_of(text, begin);
            if (rest.starts_with(open)) {
                depth++;
                begin += open.size();
            } else if (rest.starts_with(close)) {
                if (!--depth) {
                    end = begin + close.size();
                    return true;
                }
                begin += close.size();
            } else {
                begin++;
            }
        }
        return false;
    }
    void skip_blanks()
    {
        while (!done() && isspace(static_cast<unsigned char>(text[next])))
            next++;
    }
};

class Verification
{
  public:
    explicit Verification(pp::Context *of) : p(of)
    {
    }
    int run();

  private:
    void records_read();
    void record_add(const diag::Record *record);
    void file_read(uint32_t index);
    void comment_read(uint32_t at, std::string_view comment);
    void directive_read(Reader &reader, uint32_t at);
    bool place_read(Reader &reader, Directive *directive, const char *kind);
    bool count_read(Reader &reader, Directive *directive, uint32_t at,
                    const char *kind);
    void text_read(Reader &reader, Directive *directive, const char *kind);
    bool is_prefix(std::string_view name) const;
    void markers_resolve();
    void expression_check(const Directive &directive);
    Place place_of(uint32_t location) const;
    uint32_t line_start(uint32_t at, uint32_t line) const;
    bool matches(const Directive &directive, std::string_view text) const;
    bool is_at(const Directive &directive, const Seen &one) const;
    int compare(Severity severity);
    void heading(common::Buffer *out, Severity severity, bool unexpected) const;
    std::string_view keep(std::string_view text);
    VFORMAT(4, 5)
    void problem(Severity severity, uint32_t at, const char *format, ...);
    void say(std::string_view text) const;
    void list_say(Severity severity, bool unexpected,
                  const common::Buffer &places) const;

    pp::Context *p;
    Status status = Status::NoDirectives;
    std::string_view no_diagnostics; /* its first directive */
    common::Owned<common::vector<Seen>> seen;
    common::Owned<common::vector<Directive>> directives;
    common::Owned<common::vector<Marker>> markers;
};

std::string_view Verification::keep(std::string_view text)
{
    return {pp::string_copy(p, text.data(), text.size()), text.size()};
}

/* what is wrong with a directive is a diagnostic as the unit's own are */
void Verification::problem(Severity severity, uint32_t at, const char *format,
                           ...)
{
    va_list arguments{}, again{};
    va_start(arguments, format);
    va_copy(again, arguments);
    const int length = std::max(vsnprintf(nullptr, 0, format, arguments), 0);
    va_end(arguments);
    common::Owned<common::vector<char>> message;
    message.resize(static_cast<size_t>(length) + 1);
    vsnprintf(message.data(), message.size(), format, again);
    va_end(again);
    seen.push_back(
        {.severity = severity,
         .place = place_of(at),
         .text = keep({message.data(), static_cast<size_t>(length)})});
}

Place Verification::place_of(uint32_t location) const
{
    const pp::FileEntry *e = nullptr;
    if (location != UINT32_MAX)
        e = pp::location_file_entry(p, location);
    if (!e || location - e->location_base > e->lex_file->size)
        return {};
    return {.file = e->lex_file,
            .name = e->spelled_path ? e->spelled_path : e->name,
            .line = pp::location_line(p, location)};
}

void Verification::record_add(const diag::Record *record)
{
    /* (clang's text printer adds these: no diagnostics) */
    const std::string_view text = record->msg;
    if (record->level == diag::LevelNote &&
        text.starts_with("expanded from macro '"))
        return;
    Severity severity = Severity::Error;
    if (record->level == diag::LevelNote)
        severity = Severity::Note;
    else if (record->level == diag::LevelRemark)
        severity = Severity::Remark;
    else if (record->level == diag::LevelWarning)
        severity = Severity::Warning;
    seen.push_back(
        {.severity = severity, .place = place_of(record->loc), .text = text});
}

void Verification::records_read()
{
    for (const diag::Record *r = p->diagnostics.head; r; r = r->next) {
        record_add(r);
        for (const diag::Record *note = r->kids; note; note = note->next)
            record_add(note);
    }
}

/* the comments of a file, which lie between its tokens, but for those in a
   group that was skipped */
void Verification::file_read(uint32_t index)
{
    const pp::FileEntry e = p->files[index];
    if (!e.lex_file || e.lex_file == p->builtin_file)
        return;
    pp::file_text_need(&e);
    const lex::File &file = *e.lex_file;
    const std::string_view text(file.src, file.size);
    size_t from = 0;
    uint32_t skipped = 0;
    for (uint32_t t = 0; t <= file.ntok; t++) {
        const size_t to = t < file.ntok ? file.tok[t].off : text.size();
        for (size_t i = from; i + 1 < to; i++) {
            if (text[i] != '/' || (text[i + 1] != '/' && text[i + 1] != '*'))
                continue;
            size_t end = 0;
            if (text[i + 1] == '*') {
                end = text.find("*/", i + 2);
                end = end == std::string_view::npos ? to : end + 2;
            } else {
                for (end = i; end < to && text[end] != '\n'; end++) {
                    const std::string_view rest = part_of(text, end);
                    if (rest.starts_with("\\\n"))
                        end++;
                    else if (rest.starts_with("\\\r\n"))
                        end += 2;
                }
                end = std::min(end, to);
            }
            while (skipped < p->verify_skipped.size() &&
                   (p->verify_skipped[skipped].file != index ||
                    p->verify_skipped[skipped].to <= i))
                skipped++;
            if (skipped == p->verify_skipped.size() ||
                p->verify_skipped[skipped].from > i)
                comment_read(e.location_base + static_cast<uint32_t>(i),
                             part_of(text, i, end - i));
            i = end - 1;
        }
        if (t < file.ntok)
            from = to + file.tok[t].len;
    }
}

void Verification::comment_read(uint32_t at, std::string_view comment)
{
    if (comment.contains('\\')) {
        /* (without its line splices) */
        common::Buffer joined = {};
        for (size_t i = 0; i < comment.size(); i++) {
            const std::string_view rest = part_of(comment, i);
            if (rest.starts_with("\\\r\n"))
                i += 2;
            else if (rest.starts_with("\\\n") || rest.starts_with("\\\r"))
                i++;
            else
                common::buffer_append(&joined, &comment[i], 1);
        }
        comment = keep({joined.p, joined.n});
        common::buffer_release(&joined);
    }
    for (Reader reader{.text = comment}; reader.find_word("#");
         reader.advance()) {
        reader.next = reader.begin;
        if (!reader.at_marker()) {
            reader.at("#");
            continue;
        }
        bool known = false;
        for (Marker &marker : markers) {
            if (marker.name != reader.match())
                continue;
            marker.again = at;
            known = true;
        }
        if (!known)
            markers.push_back({.name = reader.match(), .at = at});
    }
    std::string_view only;
    if (p->options->verify_prefix_count == 1)
        only = p->options->verify_prefixes[0];
    Reader reader{.text = comment};
    while (reader.find_directive(only))
        directive_read(reader, at);
}

bool Verification::is_prefix(std::string_view name) const
{
    for (int i = 0; i < p->options->verify_prefix_count; i++)
        if (name == p->options->verify_prefixes[i])
            return true;
    return false;
}

void Verification::directive_read(Reader &reader, uint32_t at)
{
    Directive directive{
        .spelling = reader.match(), .at = at, .written = place_of(at)};
    reader.advance();
    std::string_view name = directive.spelling;
    const char *kind = "string";
    if (name.ends_with("-re")) {
        directive.regular_expression = true;
        kind = "regex";
        name.remove_suffix(3);
    }
    constexpr std::string_view none = "-no-diagnostics";
    if (name.ends_with(none)) {
        name.remove_suffix(none.size());
        if (directive.regular_expression || !is_prefix(name))
            return;
        if (status == Status::Directives) {
            problem(Severity::Error, at,
                    "'%.*s' directive cannot follow other expected directives",
                    static_cast<int>(directive.spelling.size()),
                    directive.spelling.data());
        } else if (status == Status::NoDirectives) {
            status = Status::NoDiagnostics;
            no_diagnostics = directive.spelling;
        }
        return;
    }
    bool known = false;
    for (size_t i = 0; i < std::size(severity_names) && !known; i++) {
        const std::string_view severity = severity_names[i];
        if (!name.ends_with(severity) || name.size() <= severity.size() ||
            name[name.size() - severity.size() - 1] != '-')
            continue;
        known = true;
        directive.severity = static_cast<Severity>(i);
        name.remove_suffix(severity.size() + 1);
    }
    if (!known || !is_prefix(name))
        return;
    if (status == Status::NoDiagnostics) {
        problem(Severity::Error, at,
                "'%.*s' directive cannot follow '%.*s' directive",
                static_cast<int>(directive.spelling.size()),
                directive.spelling.data(),
                static_cast<int>(no_diagnostics.size()), no_diagnostics.data());
        return;
    }
    status = Status::Directives;
    directive.place = directive.written;
    if (reader.at("@")) {
        reader.advance();
        if (!place_read(reader, &directive, kind))
            return;
    }
    reader.skip_blanks();
    if (!count_read(reader, &directive, at, kind))
        return;
    reader.skip_blanks();
    text_read(reader, &directive, kind);
}

/* the location of the first byte of a line of the file `at` is in, the last
   one's when it has not so many */
uint32_t Verification::line_start(uint32_t at, uint32_t line) const
{
    const pp::FileEntry *e = pp::location_file_entry(p, at);
    const std::string_view text(e->lex_file->src, e->lex_file->size);
    size_t start = 0;
    for (; line > 1; line--) {
        const size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
            break;
        start = end + 1;
    }
    return e->location_base + static_cast<uint32_t>(start);
}

/* after @: +N, -N, N, #marker, *, FILE:N, FILE:* or *:* */
bool Verification::place_read(Reader &reader, Directive *directive,
                              const char *kind)
{
    const uint32_t at = directive->at;
    const pp::FileEntry *e = pp::location_file_entry(p, at);
    uint32_t line = 0;
    bool found = false;
    const bool plus = reader.at("+");
    if (plus || reader.at("-")) {
        reader.advance();
        const uint32_t here = pp::file_line_of_offset(e->lex_file, e->skeleton,
                                                      at - e->location_base);
        if (reader.at_number(&line) && (plus || line < here)) {
            found = true;
            directive->place =
                place_of(line_start(at, plus ? here + line : here - line));
        }
    } else if (reader.at_number(&line)) {
        found = line > 0;
        if (found)
            directive->place = place_of(line_start(at, line));
    } else if (reader.at_marker()) {
        found = true;
        directive->marker = reader.match();
    } else if (const size_t colon = reader.text.find(':', reader.next);
               colon != std::string_view::npos) {
        const std::string_view name =
            part_of(reader.text, reader.next, colon - reader.next);
        reader.next = colon + 1;
        reader.end = reader.next;
        const auto offset = static_cast<uint32_t>(reader.next);
        if (name == "*") {
            directive->any_file = true;
            if (!reader.at("*")) {
                problem(Severity::Error, at + offset,
                        "missing or invalid line number following '@' in "
                        "expected '*'");
                return false;
            }
            found = directive->any_line = true;
        } else {
            const std::string_view includer =
                e->spelled_path ? e->spelled_path : e->name;
            const pp::PpContext from{
                .lex_file = e->lex_file,
                .search_directory = -1,
                .spelled_path = includer.data(),
                .spelled_directory_length =
                    static_cast<uint32_t>(includer.rfind('/') + 1)};
            int32_t directory = -1;
            const char *path = nullptr;
            const pp::IncludeAnswer *answer = nullptr;
            const lex::File *file =
                pp::include_find(p, &from, name.data(), name.size(), false,
                                 false, &directory, &path, &answer);
            if (!file) {
                problem(Severity::Error, at + offset,
                        "file '%.*s' could not be located in expected %s",
                        static_cast<int>(name.size()), name.data(), kind);
                return false;
            }
            directive->place = {.file = file, .name = path, .line = 1};
            if (reader.at_number(&line) && line > 0) {
                found = true;
                directive->place.line = line;
            } else if (reader.at("*")) {
                found = directive->any_line = true;
            }
        }
    } else if (reader.at("*")) {
        found = directive->any_line = true;
        directive->any_file = true;
    }
    if (!found) {
        problem(Severity::Error, at + static_cast<uint32_t>(reader.next),
                "missing or invalid line number following '@' in expected %s",
                kind);
        return false;
    }
    reader.advance();
    return true;
}

/* N, N+, N-M or + */
bool Verification::count_read(Reader &reader, Directive *directive, uint32_t at,
                              const char *kind)
{
    if (reader.at_number(&directive->least)) {
        reader.advance();
        directive->most = directive->least;
        if (reader.at("+")) {
            directive->most = UINT32_MAX;
            reader.advance();
        } else if (reader.at("-")) {
            reader.advance();
            if (!reader.at_number(&directive->most) ||
                directive->most < directive->least) {
                problem(Severity::Error,
                        at + static_cast<uint32_t>(reader.next),
                        "invalid range following '-' in expected %s", kind);
                return false;
            }
            reader.advance();
        }
    } else if (reader.at("+")) {
        directive->most = UINT32_MAX;
        reader.advance();
    }
    return true;
}

/* {{text}}, with more braces when the text has some */
void Verification::text_read(Reader &reader, Directive *directive,
                             const char *kind)
{
    const uint32_t at = directive->at;
    if (!reader.at("{{")) {
        problem(Severity::Error, at + static_cast<uint32_t>(reader.next),
                "cannot find start ('{{') of expected %s", kind);
        return;
    }
    const size_t open = reader.next;
    reader.advance();
    while (!directive->regular_expression && reader.at("{"))
        reader.advance();
    const size_t content = reader.next;
    static constexpr std::string_view braces =
        "}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}";
    const std::string_view close = part_of(braces, 0, content - open);
    if (!reader.find_close(part_of(reader.text, open, content - open), close)) {
        problem(Severity::Error, at + static_cast<uint32_t>(content),
                "cannot find end ('%.*s') of expected %s",
                static_cast<int>(close.size()), close.data(), kind);
        return;
    }
    const std::string_view written =
        part_of(reader.text, content, reader.begin - content);
    reader.advance();
    common::Buffer text = {};
    for (size_t i = 0; i < written.size(); i++) {
        if (part_of(written, i).starts_with("\\n")) {
            common::buffer_string_append(&text, "\n");
            i++;
        } else {
            common::buffer_append(&text, &written[i], 1);
        }
    }
    directive->text = keep({text.p, text.n});
    common::buffer_release(&text);
    if (directive->regular_expression) {
        if (!directive->text.contains("{{")) {
            reader.next = reader.text.size(); /* (clang reads no further) */
            problem(Severity::Error, at + static_cast<uint32_t>(content),
                    "cannot find start of regex ('{{') in %.*s",
                    static_cast<int>(directive->text.size()),
                    directive->text.data());
            return;
        }
        expression_check(*directive);
    }
    directives.push_back(*directive);
}

/* a directive's text as one regular expression: what is in {{ }} is one,
   the rest stands for itself */
void expression_of(std::string_view text, common::Buffer *out)
{
    while (!text.empty()) {
        if (text.starts_with("{{")) {
            size_t end = text.find("}}", 2);
            if (end == std::string_view::npos)
                end = text.size();
            common::buffer_string_append(out, "(");
            common::buffer_append(out, text.data() + 2, end - 2);
            common::buffer_string_append(out, ")");
            text.remove_prefix(std::min(end + 2, text.size()));
            continue;
        }
        const char c = text.front();
        if (strchr("()^$|*+?.[]\\{}", c) && c)
            common::buffer_string_append(out, "\\");
        common::buffer_append(out, &c, 1);
        text.remove_prefix(1);
    }
}

void Verification::expression_check(const Directive &directive)
{
    common::Buffer pattern = {};
    expression_of(directive.text, &pattern);
    const common::RegularExpression expression(pattern.p, pattern.n);
    if (expression.error())
        problem(Severity::Error, directive.at, "invalid expected regex: %s",
                expression.error());
    common::buffer_release(&pattern);
}

bool Verification::matches(const Directive &directive,
                           std::string_view text) const
{
    if (!directive.regular_expression)
        return text.contains(directive.text);
    common::Buffer pattern = {};
    expression_of(directive.text, &pattern);
    const common::RegularExpression expression(pattern.p, pattern.n);
    common::buffer_release(&pattern);
    return expression.search(text.data(), text.size());
}

void Verification::markers_resolve()
{
    uint32_t kept = 0;
    for (auto directive : directives) {
        bool found = directive.marker.empty();
        for (Marker &marker : markers) {
            if (found || marker.name != directive.marker)
                continue;
            found = true;
            directive.place = place_of(marker.at);
            if (!marker.again || marker.ambiguous_reported)
                continue;
            marker.ambiguous_reported = true;
            const auto length = static_cast<int>(marker.name.size());
            problem(Severity::Error, directive.at,
                    "reference to marker '%.*s' is ambiguous", length,
                    marker.name.data());
            for (uint32_t at : {marker.at, marker.again})
                problem(Severity::Note, at,
                        "ambiguous marker '%.*s' is defined here", length,
                        marker.name.data());
        }
        if (found)
            directives[kept++] = directive;
        else
            problem(Severity::Error, directive.at,
                    "use of undefined marker '%.*s'",
                    static_cast<int>(directive.marker.size()),
                    directive.marker.data());
    }
    directives.resize(kept);
}

bool Verification::is_at(const Directive &directive, const Seen &one) const
{
    if (!directive.any_line && directive.place.line != one.place.line)
        return false;
    if (directive.any_file || directive.place.file == one.place.file)
        return true;
    /* (one in no file, the command line's, is the main file's) */
    const bool in_file = one.place.file && one.place.file != p->builtin_file;
    return !in_file &&
           directive.place.file == p->files[p->main_file_index].lex_file;
}

void Verification::heading(common::Buffer *out, Severity severity,
                           bool unexpected) const
{
    const char *name = severity_names[static_cast<uint8_t>(severity)];
    common::buffer_string_append(out, "error: ");
    if (p->options->verify_prefix_count == 1)
        common::buffer_format_append(out, "'%s-%s' diagnostics ",
                                     p->options->verify_prefixes[0], name);
    else
        common::buffer_format_append(out, "diagnostics with '%s' severity ",
                                     name);
    common::buffer_string_append(out, unexpected ? "seen but not expected: "
                                                 : "expected but not seen: ");
}

/* the diagnostics of one severity against its directives: how many of
   either have no other */
int Verification::compare(Severity severity)
{
    common::Buffer missing = {}, unexpected = {};
    int missing_count = 0, unexpected_count = 0;
    for (const Directive &directive : directives) {
        if (directive.severity != severity)
            continue;
        for (uint32_t i = 0; i < directive.most; i++) {
            bool found = false;
            for (Seen &one : seen) {
                if (one.taken || one.severity != severity ||
                    !is_at(directive, one) || !matches(directive, one.text))
                    continue;
                one.taken = found = true;
                break;
            }
            if (found)
                continue;
            if (i >= directive.least)
                break;
            missing_count++;
            common::buffer_format_append(&missing, "\n  File %s",
                                         directive.any_file ||
                                                 !directive.place.name
                                             ? "*"
                                             : directive.place.name);
            if (directive.any_line)
                common::buffer_string_append(&missing, " Line *");
            else
                common::buffer_format_append(&missing, " Line %u",
                                             directive.place.line);
            if (directive.any_line || directive.any_file ||
                directive.place.file != directive.written.file ||
                directive.place.line != directive.written.line)
                common::buffer_format_append(
                    &missing, " (directive at %s:%u)",
                    directive.written.name ? directive.written.name : "",
                    directive.written.line);
            if (p->options->verify_prefix_count != 1)
                common::buffer_format_append(
                    &missing, " '%.*s'",
                    static_cast<int>(directive.spelling.size()),
                    directive.spelling.data());
            common::buffer_string_append(&missing, ": ");
            common::buffer_append(&missing, directive.text.data(),
                                  directive.text.size());
        }
    }
    const bool ignored =
        p->options->verify_ignored >> static_cast<uint8_t>(severity) & 1;
    for (const Seen &one : seen) {
        if (one.taken || ignored || one.severity != severity)
            continue;
        unexpected_count++;
        if (one.place.file == p->builtin_file || !one.place.file)
            common::buffer_string_append(&unexpected, "\n  (frontend)");
        else
            common::buffer_format_append(&unexpected, "\n  File %s Line %u",
                                         one.place.name, one.place.line);
        common::buffer_string_append(&unexpected, ": ");
        common::buffer_append(&unexpected, one.text.data(), one.text.size());
    }
    if (missing_count)
        list_say(severity, false, missing);
    if (unexpected_count)
        list_say(severity, true, unexpected);
    common::buffer_release(&missing);
    common::buffer_release(&unexpected);
    return missing_count + unexpected_count;
}

/* "error: " and each error of its kind on a line of its own */
void Verification::say(std::string_view text) const
{
    if (text.empty())
        return;
    if (const common::MessageSink *sink = p->options->verify_messages) {
        text.remove_prefix(std::string_view("error: ").size());
        text.remove_suffix(1); /* the line's end */
        sink->take(sink->context, {.id = "expected-diagnostics", .text = text});
        return;
    }
    const int fd = p->options->errfd ? p->options->errfd : 2;
    (void)port::file_write_all(fd, text.data(), text.size());
}

void Verification::list_say(Severity severity, bool unexpected,
                            const common::Buffer &places) const
{
    common::Buffer out = {};
    heading(&out, severity, unexpected);
    common::buffer_append(&out, places.p, places.n);
    common::buffer_string_append(&out, "\n");
    say({out.p, out.n});
    common::buffer_release(&out);
}

int Verification::run()
{
    records_read();
    for (uint32_t i = 0; i < p->file_count; i++)
        file_read(i);
    markers_resolve();
    int problems = 0;
    common::Buffer text = {};
    if (status == Status::NoDirectives) {
        common::buffer_format_append(
            &text,
            "error: no expected directives found: consider use of "
            "'%s-no-diagnostics'\n",
            p->options->verify_prefixes[0]);
        say({text.p, text.n});
        problems++;
    }
    for (size_t i = 0; i < std::size(severity_names); i++)
        problems += compare(static_cast<Severity>(i));
    text.n = 0;
    common::buffer_format_append(&text, "%d error%s generated.\n", problems,
                                 problems == 1 ? "" : "s");
    /* (who takes the messages counts them) */
    if (problems && !p->options->verify_messages)
        say({text.p, text.n});
    common::buffer_release(&text);
    return problems;
}

} // namespace

/* a group [from, to) of the file being read is skipped: its comments say
   nothing */
void verify_skip(pp::Context *p, const pp::PpContext *c, uint32_t after,
                 uint32_t before)
{
    const lex::Token &last = c->lexed_tokens[after];
    const char *from = pp::comment_line_end(c->source + last.off + last.len);
    p->verify_skipped.push_back(
        {.file = c->file_index,
         .from = static_cast<uint32_t>(from - c->source),
         .to = c->lexed_tokens[before].off});
}

void diagnostics_finish(pp::Context *p)
{
    if (!p->options->verify_prefix_count) {
        diag::summary_print(&p->diagnostics);
        return;
    }
    diag::finish(&p->diagnostics);
    *p->options->verify_problems = Verification(p).run();
}

} // namespace pp
} // extern "C++"
