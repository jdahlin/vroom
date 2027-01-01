/*
 * unit.cpp: a crate's memory, source texts, interned names and diagnostics
 * (unit.h).
 */
module;

#include <algorithm>
#include <array>
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

const char *Pool::text(const char *a, size_t a_length, const char *b,
                       size_t b_length, const char *c)
{
    size_t c_length = strlen(c);
    auto *made =
        static_cast<char *>(allocate(a_length + b_length + c_length + 1));
    memcpy(made, a, a_length);
    memcpy(made + a_length, b, b_length);
    memcpy(made + a_length + b_length, c, c_length + 1);
    return made;
}

Name Unit::intern(const char *text, uint32_t length)
{
    if (names.empty())
        names.push_back({.text = ""}); /* (Name 0: none) */
    /* (a name's text is a slice of a source text or a literal: it stays) */
    if (is_matching && !index.contains(common::string_key(text, length)))
        text = outside.text(text, length, "", 0, "");
    auto [at, added] =
        index.try_emplace(common::string_key(text, length), names.size());
    if (added)
        names.push_back({.text = text, .length = length});
    return {at->second};
}

Name Unit::intern(const char *text)
{
    return intern(text, static_cast<uint32_t>(strlen(text)));
}

/* ---- source texts ---- */

/* the last that the path begins with, by whole names */
static const char *remapped(Unit &unit, const SourceText &of)
{
    const std::string_view path = of.path;
    const List<Remapping> &all = of.crate->remappings;
    for (uint32_t i = all.count; i-- > 0;) {
        const Remapping &one = all[i];
        std::string_view rest = path;
        if (!path.starts_with(one.from))
            continue;
        rest.remove_prefix(one.from.size());
        /* (what is absolute is behind nothing) */
        if (one.from.empty() && path.starts_with('/'))
            return of.path;
        const bool is_whole = one.from.empty() || one.from.ends_with('/') ||
                              rest.empty() || rest.starts_with('/');
        if (!is_whole)
            continue;
        while (rest.starts_with('/'))
            rest.remove_prefix(1);
        const char *between = "/";
        if (one.to.empty() || one.to.ends_with('/') || rest.empty())
            between = "";
        return unit.pool.text(unit.pool.text(one.to.data(), one.to.size(),
                                             between, strlen(between), ""),
                              one.to.size() + strlen(between), rest.data(),
                              rest.size(), "");
    }
    return of.path;
}

const char *Unit::path_in_program(const SourceText &of)
{
    if (!of.crate || !of.crate->remaps_program)
        return of.path;
    return remapped(*this, of);
}

const char *Unit::path_in_message(const SourceText &of)
{
    if (!of.crate || !of.crate->remaps_messages)
        return of.path;
    return remapped(*this, of);
}

uint32_t Unit::add_source(const char *path, const char *text, size_t length)
{
    uint32_t base = 0;
    if (!sources.empty()) {
        const SourceText &before = sources[sources.size() - 1];
        /* (one past a text's end is its End token's) */
        base = before.base + before.length + 1;
    }
    /* (a Location is 32 bits) */
    if (length >= size_t{UINT32_MAX} - base) {
        say("`%s` is too large", path);
        errors++;
        text = "";
        length = 0;
    }
    sources.push_back({.path = path,
                       .text = text,
                       .length = static_cast<uint32_t>(length),
                       .base = base});
    return sources.size() - 1;
}

bool Unit::is_absolute(std::string_view text)
{
    std::array<char, 3> starts{};
    for (size_t i = 0; i < text.size() && i + 1 < starts.size(); i++)
        starts[i] = text[i];
    return port::path_is_absolute(starts.data());
}

size_t Unit::directory_length(const char *path)
{
    const char *last = port::path_last_separator(path);
    if (!last)
        return 0;
    return static_cast<size_t>(last - path) + 1;
}

bool Unit::is_readable(const char *path) const
{
    std::array<char, 4096> joined{};
    const char *from = directory;
    if (!from)
        from = ".";
    return port::vpath_join(from, path, joined.data(), joined.size()) &&
           port::path_access(joined.data(), port::ACCESS_READ) == 0;
}

void SourceText::note_file(const char *at)
{
    port::FileStat st{};
    if (port::path_stat(at, &st))
        return;
    device = st.st_dev;
    file = st.st_ino;
    size = st.st_size;
    modified = st.st_mtim;
}

bool SourceText::is_as_noted(const char *directory) const
{
    if (!file)
        return true;
    if (!directory)
        directory = ".";
    std::array<char, 4096> joined{};
    SourceText now;
    if (!port::vpath_join(directory, path, joined.data(), joined.size()))
        return false;
    now.note_file(joined.data());
    return now.device == device && now.file == file && now.size == size &&
           now.modified.tv_sec == modified.tv_sec &&
           now.modified.tv_nsec == modified.tv_nsec;
}

bool Unit::load(const char *path, uint32_t &source, bool is_raw)
{
    std::array<char, 4096> joined{};
    const char *from = directory;
    if (!from)
        from = ".";
    errno = ENAMETOOLONG;
    if (!port::vpath_join(from, path, joined.data(), joined.size()))
        return false;
    size_t length = 0;
    void *read = port::file_read(port::CURRENT_DIR, joined.data(), &length);
    if (!read)
        return false;
    /* (names are slices of it) */
    auto *kept = static_cast<char *>(lasting().allocate(length + 1));
    memcpy(kept, read, length + 1);
    free(read);
    if (!is_raw && memchr(kept, '\r', length)) {
        size_t to = 0;
        for (size_t i = 0; i < length; i++)
            if (kept[i] != '\r' || kept[i + 1] != '\n')
                kept[to++] = kept[i];
        kept[to] = '\0';
        length = to;
    }
    source = add_source(path, kept, length);
    sources[source].note_file(joined.data());
    return true;
}

const SourceText *Unit::place_of_source(Location at) const
{
    size_t first = 0, last = sources.size();
    while (last - first > 1) {
        const size_t middle = first + (last - first) / 2;
        if (sources[middle].base > at.at)
            last = middle;
        else
            first = middle;
    }
    return &sources[first];
}

Place Unit::place_of(Location at)
{
    const SourceText *found = place_of_source(at);
    SourceText &source = sources[static_cast<size_t>(found - sources.data())];
    if (source.lines.empty()) {
        OwnedArray<uint32_t> lines;
        lines.push_back(0);
        for (uint32_t i = 0; i < source.length; i++)
            if (source.text[i] == '\n')
                lines.push_back(i + 1);
        source.lines = pool.list(lines);
    }
    uint32_t offset = std::min(at.at - source.base, source.length);
    const uint32_t *after =
        std::upper_bound(source.lines.begin(), source.lines.end(), offset);
    Place place{.source = found,
                .line = static_cast<uint32_t>(after - source.lines.begin()),
                .column = 1};
    /* (a column counts characters: not UTF-8's continuation bytes) */
    for (uint32_t i = after[-1]; i < offset; i++)
        if ((source.text[i] & 0xc0) != 0x80)
            place.column++;
    return place;
}

bool file_mapped(const char *directory, const char *path,
                 port::FileMapping &file)
{
    if (!directory)
        directory = ".";
    std::array<char, 4096> joined{};
    port::FileStat st{};
    return port::vpath_join(directory, path, joined.data(), joined.size()) &&
           port::file_map(joined.data(), &file, &st);
}

std::string_view Unit::text_at(const Token &token) const
{
    if (token.written)
        return written(token.written);
    if (token.kind == TokenKind::Identifier && !token.is_raw)
        return written(token.name);
    if (token.kind >= TokenKind::LeftParenthesis)
        return token_spelling(token.kind);
    const SourceText &source = *place_of_source(token.at);
    return {source.text + (token.at.at - source.base), token.length};
}

Trait *Unit::lang_trait(Name name) const
{
    for (const LangItem &item : lang_items)
        if (item.name == name && item.trait)
            return item.trait;
    return nullptr;
}

uint32_t Unit::site(uint32_t expansion) const
{
    while (expansion && expansions[expansion].is_transparent)
        expansion = expansions[expansion].call.expansion;
    return expansion;
}

uint32_t Unit::edition_at(Location at, const Module &in) const
{
    uint32_t edition = in.edition;
    /* (a macro that a macro defines has the edition of that one) */
    while (at.expansion) {
        const MacroRules &by = *expansions[at.expansion].macro;
        edition = by.scope->root()->edition;
        at = by.at;
    }
    return edition;
}

Location Unit::outermost_call(Location at) const
{
    while (at.expansion)
        at = expansions[at.expansion].call;
    return at;
}

static std::string_view source_line(const Place &place)
{
    /* (the text may have NULs) */
    const char *line = place.source->text;
    const char *end = line + place.source->length;
    for (uint32_t n = 1; n < place.line; line++)
        if (*line == '\n')
            n++;
    size_t length = 0;
    while (line + length < end && line[length] != '\n')
        length++;
    return {line, length};
}

/* the source line of `place` with a caret below its column */
static void show_line(int fd, const Place &place)
{
    const std::string_view text = source_line(place);
    const char *line = text.data();
    dprintf(fd, "%5u | %.*s\n      | ", place.line,
            static_cast<int>(text.size()), line);
    uint32_t column = 1;
    for (const char *c = line; column < place.column; c++) {
        if ((c[1] & 0xc0) != 0x80)
            column++;
        char shown = ' ';
        if (*c == '\t')
            shown = '\t';
        if ((*c & 0xc0) != 0x80)
            dprintf(fd, "%c", shown);
    }
    dprintf(fd, "^\n");
}

/* a message about `place` */
static void tell(Unit &unit, common::MessageLevel level, const Place &place,
                 std::string_view text, std::string_view id = {})
{
    if (unit.messages) {
        unit.messages->take(unit.messages->context,
                            {.level = level,
                             .id = id,
                             .text = text,
                             .path = unit.path_in_message(*place.source),
                             .line = place.line,
                             .column = place.column,
                             .source_line = source_line(place)});
        return;
    }
    const char *kind = "error";
    if (level == common::MessageLevel::Note)
        kind = "note";
    else if (level == common::MessageLevel::Warning)
        kind = "warning";
    dprintf(unit.errfd, "%s:%u:%u: %s: %.*s\n",
            unit.path_in_message(*place.source), place.line, place.column, kind,
            static_cast<int>(text.size()), text.data());
    show_line(unit.errfd, place);
}

void Unit::say(const char *format, ...)
{
    va_list arguments{};
    va_start(arguments, format);
    if (messages) {
        common::message_give(*messages, {}, format, arguments);
    } else {
        std::array<char, 4096> text{};
        vsnprintf(text.data(), text.size(), format, arguments);
        dprintf(errfd, "error: %s\n", text.data());
    }
    va_end(arguments);
}

bool Unit::is_first(Location at, const char *code)
{
    for (const Reported &r : reported)
        if (r.at.at == at.at && r.at.expansion == at.expansion &&
            !strcmp(r.code, code))
            return false;
    reported.push_back({.at = at, .code = code});
    return true;
}

void Unit::report(Location at, const char *code, const char *format,
                  va_list arguments)
{
    constexpr uint32_t most_errors = 1000;
    std::array<char, 1024> message{};
    if (quiet) {
        hushed++;
        if (first_hushed && !*first_hushed) {
            vsnprintf(message.data(), message.size(), format, arguments);
            const char *kept = lasting().text(
                message.data(), strlen(message.data()), "", 0, "");
            *first_hushed = intern(kept);
        }
        return;
    }
    for (const Location &one : unimported)
        if (one.at == at.at && one.expansion == at.expansion) {
            hushed++;
            return;
        }
    if (errors++ >= most_errors || is_over)
        return;
    /* (what a macro of the library writes is not the user's to read) */
    while (at.expansion && expansions[at.expansion].macro->scope->in_core)
        at = expansions[at.expansion].call;
    /* (a path is resolved more than once, a generic function checked for each
       set of arguments) */
    vsnprintf(message.data(), message.size(), format, arguments);
    if (code && !is_first(at, code))
        return;
    std::array<char, 1100> whole{};
    snprintf(whole.data(), whole.size(), code ? "%s [%s]" : "%s",
             message.data(), code);
    tell(*this, common::MessageLevel::Error, place_of(at), whole.data(),
         code ? code : "");
    if (!at.expansion)
        return;
    const Expansion &from = expansions[at.expansion];
    snprintf(whole.data(), whole.size(), "in a call of `%.*s!`%s",
             length_of(from.macro->name), text_of(from.macro->name),
             from.call.expansion ? " that this one led to" : "");
    tell(*this, common::MessageLevel::Note, place_of(outermost_call(at)),
         whole.data());
}

void Unit::warn(Location at, std::string_view message)
{
    if (quiet)
        return;
    tell(*this, common::MessageLevel::Warning, place_of(outermost_call(at)),
         message);
}

std::string_view Unit::string_of(const Token &t)
{
    return {static_cast<const char *>(
                static_cast<const void *>(t.literal->text.items)),
            t.literal->text.count};
}

std::string_view Unit::architecture() const
{
    if (target == pp::PpLinuxX8664 || target == pp::PpWin64)
        return "x86_64";
    return "aarch64";
}

void Unit::error(Location at, const char *code, const char *format, ...)
{
    va_list arguments{};
    va_start(arguments, format);
    report(at, code, format, arguments);
    va_end(arguments);
}

void Unit::unsupported(Location at, const char *what)
{
    error(at, nullptr, "%s is not supported yet", what);
}

/* the files and the offsets in them of the text and the calls that it is of */
uint64_t Unit::number_of_place(uint64_t number, Location at) const
{
    while (true) {
        const SourceText &of = *place_of_source(at);
        const std::string_view path = of.path;
        number = common::hash_combine(
            number, common::digest_xxh3(path.data(), path.size()));
        number = common::hash_combine(number, at.at - of.base);
        if (!at.expansion)
            return number;
        at = expansions[at.expansion].call;
    }
}

BodyPlace Unit::place_body(const BodyPlace &outer, Location at)
{
    BodyPlace made{.inside = common::hash_combine(outer.inside, at.at)};
    for (Location of = at; of.expansion;) {
        of = expansions[of.expansion].call;
        made.inside = common::hash_combine(made.inside, of.at);
    }
    const uint32_t before = bodies_at[made.inside]++;
    made.inside = common::hash_combine(made.inside, before);
    if (at.expansion || before || outer.number)
        made.number =
            common::hash_combine(number_of_place(outer.number, at), before);
    return made;
}

uint64_t Unit::block_number(const Module &block, const BodyPlace &in)
{
    /* (the crate's name is that of another compilation: a part of one) */
    if (!block.in_core && !block.root()->name)
        return ++blocks_numbered;
    uint64_t number = number_of_place(in.number, block.at);
    /* (a macro may write one of its arguments twice in a body) */
    while (!number || !library_blocks.insert(number).second)
        number++;
    return number;
}

} // namespace rust

} // extern "C++"
