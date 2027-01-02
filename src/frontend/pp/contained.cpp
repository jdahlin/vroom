/*
 * contained.cpp: the headers that a library holds back until a program names what is in them.
 *
 *     #pragma vroom contains chrono: year month day 0y
 *     #include <__v/calendar.h>
 *
 * The #include is run only where a file of the program has one of these names, which nothing else declares: after the
 * namespace's (chrono::year), or anywhere once the namespace's name was written without a :: behind it, as a
 * using-directive and an alias do.  0y is an integer literal that ends so, and * for a name is all that the namespace
 * has: the namespace's own name is enough.  What is not named is never read, so it
 * costs nothing.
 *
 * A file is looked at once, as it is lexed: what is in a macro's replacement and in a group that is skipped counts.
 * The held header comes before the file that names it.  It cannot come there when that file is included within braces,
 * so what it names is looked at with the file around it.  A name made by ## is not seen.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

#include "common/hash-table.h"
#include "common/region.h"
#include "common/vector.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* Contained::identifiers: it is somewhere, and with no :: behind it */
inline constexpr uint8_t mentioned = 1;
inline constexpr uint8_t bare = 2;

static uint64_t qualified_key(uint32_t space, uint32_t name)
{
    return static_cast<uint64_t>(space) << 32 | name;
}

/* of the library whose header has the pragma: it includes what it uses */
static bool is_of_library(const pp::Contained &all, const char *path)
{
    return path && std::string_view(path).starts_with(std::string_view(
                       all.library.data(), all.library.size()));
}

/* "12y": the letter's bit */
static uint32_t literal_letter(const char *s, size_t n)
{
    if (n < 2 || s[n - 1] < 'a' || s[n - 1] > 'z')
        return 0;
    for (size_t i = 0; i + 1 < n; i++)
        if ((s[i] < '0' || s[i] > '9') && s[i] != '\'')
            return 0;
    return 1U << (s[n - 1] - 'a');
}

static void file_look(pp::Context *p, const lex::File *f, const char *path,
                      int32_t directory, bool nested);

/* the #include within braces whose name follows token i of f: what it has is
   looked at now.  (One that is not found is in a group that is skipped, or an
   error.) */
static void nested_look(pp::Context *p, const lex::File *f, const char *path,
                        int32_t directory, uint32_t i, bool next)
{
    const lex::Token &name = f->tok[i + 1];
    const bool angled = name.kind == lex::LexTokenLess;
    if (!angled && name.kind != lex::LexTokenString) {
        p->contained.everything = true; /* (a macro's) */
        return;
    }
    const char *b = f->src + name.off + 1;
    const char *e = b;
    while (*e && *e != '\n' && *e != (angled ? '>' : '"'))
        e++;
    pp::PpContext from{};
    from.type = pp::PpContextFile;
    from.lex_file = f;
    from.spelled_path = path;
    if (const char *separator = port::path_last_separator(path))
        from.spelled_directory_length =
            static_cast<uint32_t>(separator - path) + 1;
    from.search_directory = directory;
    int32_t found_in = -1;
    const char *found_path = nullptr;
    const pp::IncludeAnswer *answer = nullptr;
    const lex::File *found =
        pp::include_find(p, &from, b, static_cast<size_t>(e - b), angled, next,
                         &found_in, &found_path, &answer);
    if (found)
        file_look(p, found, found_path, found_in == -1 ? directory : found_in,
                  true);
}

/* what f names; nested: it is included within braces, and so is all that it
   includes */
static void file_look(pp::Context *p, const lex::File *f, const char *path,
                      int32_t directory, bool nested)
{
    pp::Contained &all = p->contained;
    /* (the C library's say extern "C" through a macro) */
    if (f == p->builtin_file || is_of_library(all, path) ||
        (directory >= p->options->xc0 && directory < p->options->xc1) ||
        !all.looked.insert(f).second)
        return;
    const uint32_t ids = port::intern_count() + 1;
    if (all.identifiers.size() < ids)
        all.identifiers.resize(ids + ids / 4);
    uint8_t *met = all.identifiers.data();
    uint32_t depth = 0;
    for (uint32_t i = 0; i < f->ntok; i++) {
        const lex::Token &t = f->tok[i];
        switch (t.kind) {
        case lex::LexTokenIdentifier: {
            /* (n::name: looked at together) */
            const lex::Token &next = f->tok[i + 1];
            met[t.id] |= mentioned;
            if (next.kind != lex::LexTokenColonColon)
                met[t.id] |= bare;
            else if (f->tok[i + 2].kind == lex::LexTokenIdentifier)
                all.qualified.insert(qualified_key(t.id, f->tok[i + 2].id));
            break;
        }
        case lex::LexTokenNumber:
            all.letters |= literal_letter(f->src + t.off, t.len);
            break;
        case lex::LexTokenLeftBrace:
            depth++;
            break;
        case lex::LexTokenRightBrace:
            depth -= depth != 0;
            break;
        case lex::LexTokenHash:
            if (!(t.flags & lex::LexTokenFlagLineStart) ||
                f->tok[i + 1].kind != lex::LexTokenIdentifier ||
                !(pp::token_spelling_equals(f, &f->tok[i + 1], "include") ||
                  pp::token_spelling_equals(f, &f->tok[i + 1], "include_next")))
                break;
            i++;
            if (nested || depth) {
                nested_look(p, f, path, directory, i, f->tok[i].len != 7);
                met = all.identifiers.data(); /* (it may have grown) */
            }
            /* (<chrono> is not the namespace's name) */
            while (i + 1 < f->ntok &&
                   !(f->tok[i + 1].flags & lex::LexTokenFlagLineStart))
                i++;
            break;
        default:
            break;
        }
    }
}

static bool is_named(const pp::Contained &all, const pp::ContainedHeader &h)
{
    if (all.everything || (all.letters & h.letters))
        return true;
    const auto met = [&](uint32_t id) {
        return id < all.identifiers.size() ? all.identifiers[id] : 0;
    };
    if (h.whole && met(h.space))
        return true;
    const bool open = met(h.space) & bare;
    for (uint32_t i = h.first; i != h.end; i++) {
        const uint32_t name = all.names[i];
        if ((met(name) & mentioned) &&
            (open || all.qualified.contains(qualified_key(h.space, name))))
            return true;
    }
    return false;
}

/* #pragma vroom contains NAMESPACE: NAME...; s to e follows `contains` */
void contained_pragma_run(pp::Context *p, const char *s, const char *e)
{
    pp::Contained &all = p->contained;
    const pp::PpContext *c = pp::file_context_current(p);

    /* (which files the unit has is no input that the header cache knows) */
    pp::header_cache_region_reject(p, __LINE__);
    if (!c)
        return;
    if (!all.on) {
        all.on = true;
        common::RegionAllocator permanent = {&p->permanent_region};
        all.names = decltype(all.names)(permanent);
        all.headers = decltype(all.headers)(permanent);
        all.identifiers = decltype(all.identifiers)(permanent);
        std::string_view place(c->spelled_path, c->spelled_directory_length);
        if (place.ends_with("__v/"))
            place.remove_suffix(4);
        all.library = {place.data(), place.size()};
        /* a shared prefix is many units'; a library's own header may be one
           that another unit imports */
        all.everything = p->prefix != nullptr;
        for (uint32_t i = 0; i < p->file_count; i++) {
            /* (looking may add to the files) */
            const pp::FileEntry file = p->files[i];
            if (i == p->main_file_index &&
                is_of_library(all, file.spelled_path))
                all.everything = true;
            else if (file.lex_file && file.spelled_path &&
                     file.is_system != 2 && !file.module_file)
                file_look(p, file.lex_file, file.spelled_path, -1, false);
        }
    }
    pp::ContainedHeader made = {.first = all.names.size()};
    while (s < e) {
        const char *b = s;
        while (s < e && *s != ' ' && *s != '\t' && *s != ':')
            s++;
        if (s == b) {
            s++;
            continue;
        }
        const auto length = static_cast<size_t>(s - b);
        if (*b == '*') {
            made.whole = true;
            continue;
        }
        if (*b >= '0' && *b <= '9') {
            made.letters |= literal_letter(b, length);
            continue;
        }
        std::array<char, 80> padded{};
        if (length >= padded.size() - 16)
            continue;
        memcpy(padded.data(), b, length);
        const uint32_t id = port::intern_copy(padded.data(), length);
        if (!made.space)
            made.space = id;
        else
            all.names.push_back(id);
    }
    made.end = all.names.size();
    all.headers.push_back(made);
    all.next = true;
}

/* f is about to be entered; false: it is held back */
bool contained_enters(pp::Context *p, const lex::File *f, const char *path,
                      int32_t directory)
{
    pp::Contained &all = p->contained;
    if (all.next) {
        all.next = false;
        pp::ContainedHeader &h = all.headers.back();
        h.file = f;
        h.path = path;
        h.directory = directory;
        h.waits = !is_named(all, h);
        return !h.waits;
    }
    /* (the library's header that another of its own includes) */
    for (pp::ContainedHeader &h : all.headers)
        if (h.file == f)
            h.waits = false;
    return true;
}

/* the program's file f is entered: whether a header that waits is for it */
bool contained_file_names(pp::Context *p, const lex::File *f, const char *path,
                          int32_t directory, uint8_t system)
{
    pp::Contained &all = p->contained;
    if (system == 2 || is_of_library(all, path))
        return false;
    file_look(p, f, path, directory, false);
    for (const pp::ContainedHeader &h : all.headers)
        if (h.waits && is_named(all, h))
            return true;
    return false;
}

/* ... and they are entered, to be read before it */
void contained_enter(pp::Context *p)
{
    pp::Contained &all = p->contained;
    pp::header_cache_region_reject(p, __LINE__);
    for (uint32_t i = all.headers.size(); i-- > 0;) {
        const pp::ContainedHeader h = all.headers[i];
        if (h.waits && is_named(all, h))
            pp::file_enter(p, h.file, h.path, h.directory);
    }
}

/* a cached header's files, which would not be entered: false, where one of
   them names what waits */
bool contained_cached_is_valid(pp::Context *p, const pp::HeaderCacheEntry *e)
{
    bool valid = true;
    for (uint32_t i = 0; i < e->file_count; i++)
        valid &= !contained_file_names(p, e->files[i].f, e->files[i].spath, -1,
                                       e->files[i].sys);
    for (uint32_t i = 0; i < e->child_count; i++)
        valid &= contained_cached_is_valid(p, e->children[i].e);
    return valid;
}

} // namespace pp

} // extern "C++"
