/*
 * unit.cpp: a crate's memory, source texts, interned names and diagnostics
 * (unit.h).
 */
#include "macros.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <array>

#include "frontend/pp/pp.h"
#include "port/fd.h"
#include "port/file.h"

namespace rust
{

Pool::~Pool()
{
    while (last) {
        Chunk *before = last->before;
        cplusplus::heap_free(last);
        last = before;
    }
}

void *Pool::take(size_t bytes)
{
    constexpr size_t chunk_bytes = size_t{64} * 1024;
    constexpr size_t granule = 16;
    bytes = (bytes + granule - 1) / granule * granule;
    if (used + bytes > room) {
        size_t size = std::max(chunk_bytes, bytes + granule);
        auto *chunk = static_cast<Chunk *>(cplusplus::heap_malloc(size));
        if (!chunk)
            common::out_of_memory();
        chunk->before = last;
        last = chunk;
        used = granule;
        room = size;
    }
    char *at = static_cast<char *>(static_cast<void *>(last)) + used;
    used += bytes;
    return at;
}

const char *Pool::text(const char *a, size_t a_length, const char *b,
                       size_t b_length, const char *c)
{
    size_t c_length = strlen(c);
    auto *made = static_cast<char *>(take(a_length + b_length + c_length + 1));
    memcpy(made, a, a_length);
    memcpy(made + a_length, b, b_length);
    memcpy(made + a_length + b_length, c, c_length + 1);
    return made;
}

Unit::~Unit()
{
    common::string_index_free(&index);
}

static const char *entry_text(const void *entries, uint32_t i, uint32_t *length)
{
    const NameEntry &entry = static_cast<const NameEntry *>(entries)[i];
    *length = entry.length;
    return entry.text;
}

Name Unit::intern(const char *text, uint32_t length)
{
    if (names.empty())
        names.append({.text = ""}); /* (Name 0: none) */
    uint32_t found = common::string_index_find(&index, names.data(), entry_text,
                                               text, length);
    if (found != VSTRING_INDEX_NONE)
        return {found};
    auto made = names.size();
    /* (a name's text is a slice of a source text or a literal: it stays) */
    names.append({.text = text, .length = length});
    common::string_index_add(&index, names.data(), entry_text, made);
    return {made};
}

Name Unit::intern(const char *text)
{
    return intern(text, static_cast<uint32_t>(strlen(text)));
}

bool Unit::is_named(Name name, const char *text) const
{
    const NameEntry &entry = names[name.id];
    return entry.length == strlen(text) &&
           !memcmp(entry.text, text, entry.length);
}

/* ---- source texts ---- */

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
        dprintf(errfd, "error: `%s` is too large\n", path);
        errors++;
        text = "";
        length = 0;
    }
    sources.append({.path = path,
                    .text = text,
                    .length = static_cast<uint32_t>(length),
                    .base = base});
    return sources.size() - 1;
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
    auto *kept = static_cast<char *>(pool.take(length + 1));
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
    port::FileStat st{};
    if (!port::path_stat(joined.data(), &st)) {
        sources[source].device = st.st_dev;
        sources[source].file = st.st_ino;
    }
    return true;
}

const SourceText *Unit::place_of_source(Location at) const
{
    size_t of = sources.size() - 1;
    while (of && sources[of].base > at.at)
        of--;
    return &sources[of];
}

Place Unit::place_of(Location at)
{
    const SourceText *found = place_of_source(at);
    SourceText &source = sources[static_cast<size_t>(found - sources.data())];
    if (source.lines.empty()) {
        OwnedArray<uint32_t> lines;
        lines.append(0);
        for (uint32_t i = 0; i < source.length; i++)
            if (source.text[i] == '\n')
                lines.append(i + 1);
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

std::string_view Unit::text_at(const Token &token) const
{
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

/* the source line of `place` with a caret below its column */
static void show_line(int fd, const Place &place)
{
    /* (the text may have NULs) */
    const char *line = place.source->text;
    const char *end = line + place.source->length;
    for (uint32_t n = 1; n < place.line; line++)
        if (*line == '\n')
            n++;
    int length = 0;
    while (line + length < end && line[length] != '\n')
        length++;
    dprintf(fd, "%5u | %.*s\n      | ", place.line, length, line);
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

void Unit::report(Location at, const char *code, const char *format,
                  va_list arguments)
{
    constexpr uint32_t most_errors = 50;
    if (quiet) {
        hushed++;
        return;
    }
    if (errors++ >= most_errors)
        return;
    /* (what a macro of the library writes is not the user's to read) */
    while (at.expansion && expansions[at.expansion].macro->scope->in_core)
        at = expansions[at.expansion].call;
    /* (a path is resolved more than once, a generic function checked for each
       set of arguments) */
    if (code)
        for (const Reported &r : reported)
            if (r.at.at == at.at && r.at.expansion == at.expansion &&
                !strcmp(r.code, code))
                return;
    if (code)
        reported.append({.at = at, .code = code});
    std::array<char, 1024> message{};
    vsnprintf(message.data(), message.size(), format, arguments);
    Place place = place_of(at);
    dprintf(errfd, "%s:%u:%u: error: %s", place.source->path, place.line,
            place.column, message.data());
    if (code)
        dprintf(errfd, " [%s]", code);
    dprintf(errfd, "\n");
    show_line(errfd, place);
    if (!at.expansion)
        return;
    const Expansion &from = expansions[at.expansion];
    Place call = place_of(outermost_call(at));
    dprintf(errfd, "%s:%u:%u: note: in a call of `%.*s!`", call.source->path,
            call.line, call.column, length_of(from.macro->name),
            text_of(from.macro->name));
    if (from.call.expansion)
        dprintf(errfd, " that this one led to");
    dprintf(errfd, "\n");
    show_line(errfd, call);
}

std::string_view Unit::string_of(const Token &t)
{
    return {static_cast<const char *>(static_cast<const void *>(t.text.items)),
            t.text.count};
}

std::string_view Unit::architecture() const
{
    if (target == pp::PpLinuxX8664 || target == pp::PpWin64)
        return "x86_64";
    return "aarch64";
}

void Unit::error(Location at, const char *code, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    report(at, code, format, arguments);
    va_end(arguments);
}

void Unit::unsupported(Location at, const char *what)
{
    error(at, nullptr, "%s is not supported yet", what);
}

} // namespace rust
