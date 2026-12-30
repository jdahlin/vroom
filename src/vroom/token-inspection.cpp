/* token-inspection.cpp: the preprocessor's tokens (token-inspection.h) */
#include "token-inspection.h"

#include <algorithm>
#include <array>
#include <stdio.h>
#include <string.h>

#include "common/hash.h"
#include "common/vector.h"
#include "frontend/lex/lex.h"
#include "path.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/intern.h"
#include "port/memory.h"

namespace vroom
{

bool tokens_inspected(const TokenInspection &asked)
{
    return !asked.compared.empty() || asked.hashed || asked.counted;
}

/* ---- the tokens of a text ---- */

namespace
{
/* a text and its tokens; the lexer reads and writes past the ends */
class LexedText
{
  public:
    explicit LexedText(std::string_view text) : size(text.size())
    {
        void *copy = port::memory_map(size + padding);
        memcpy(copy, text.data(), size);
        source = static_cast<char *>(copy);
        tokens = static_cast<lex::Token *>(port::memory_map(token_bytes()));
        const size_t scratch_size = lex::scratch_size(size) + padding;
        void *scratch = port::memory_map(scratch_size);
        token_count = lex::tokenize(source, size, tokens, scratch);
        port::memory_unmap(scratch, scratch_size);
    }
    LexedText(const LexedText &) = delete;
    LexedText &operator=(const LexedText &) = delete;
    ~LexedText()
    {
        port::memory_unmap(source, size + padding);
        port::memory_unmap(tokens, token_bytes());
    }

    uint32_t count() const
    {
        return token_count;
    }
    const lex::Token &operator[](uint32_t index) const
    {
        return tokens[index];
    }
    /* without its line splices; valid until the next call */
    std::string_view spelling(uint32_t index)
    {
        const lex::Token &token = tokens[index];
        if (!(token.flags & lex::LexTokenFlagSpliced))
            return {source + token.off, token.len};
        spelled.resize_for_overwrite(token.len + 1);
        return {spelled.data(),
                lex::token_spell(source, &token, spelled.data())};
    }
    uint32_t line(uint32_t index) const
    {
        const char *end = source + size;
        if (index < token_count)
            end = source + tokens[index].off;
        return 1 + static_cast<uint32_t>(
                       std::count<const char *>(source, end, '\n'));
    }

  private:
    static constexpr size_t padding = 4096;
    size_t token_bytes() const
    {
        return (size + 2) * sizeof(lex::Token);
    }

    size_t size;
    char *source;
    lex::Token *tokens;
    uint32_t token_count;
    common::Owned<common::vector<char>> spelled;
};
} // namespace

/* some tokens before and behind the one that differs */
static void context_show(const char *whose, LexedText &text, uint32_t at,
                         int listing)
{
    constexpr uint32_t around = 12;
    constexpr size_t longest = 200;
    dprintf(listing, "%s (line %u):", whose, text.line(at));
    const uint32_t end = std::min(at + around, text.count());
    for (uint32_t i = at > around ? at - around : 0; i < end; i++) {
        const std::string_view spelling = text.spelling(i);
        dprintf(listing, i == at ? " >>>%.*s<<<" : " %.*s",
                static_cast<int>(std::min(spelling.size(), longest)),
                spelling.data());
    }
    dprintf(listing, "\n");
}

static bool texts_compare(LexedText &ours, LexedText &theirs, int listing)
{
    const uint32_t common_count = std::min(ours.count(), theirs.count());
    uint32_t at = 0;
    while (at < common_count && ours[at].kind == theirs[at].kind &&
           ours.spelling(at) == theirs.spelling(at))
        at++;
    if (at == ours.count() && at == theirs.count()) {
        dprintf(listing, "same: %u tokens\n", at);
        return true;
    }
    if (at == common_count)
        dprintf(listing, "length differs: ours %u, clang %u tokens\n",
                ours.count(), theirs.count());
    else
        dprintf(listing, "token %u differs\n", at);
    context_show("ours ", ours, at, listing);
    context_show("clang", theirs, at, listing);
    return false;
}

static bool tokens_compare(std::string_view path, pp::Context &unit,
                           int listing)
{
    const char *text = nullptr;
    size_t size = 0;
    pp::text_render(&unit, &text, &size);
    if (pp::error_count(&unit))
        return false;
    port::MappedFile file;
    port::FileStat information{};
    if (!port::file_map(path.data(), &file, &information)) {
        dprintf(listing, "cannot read '%s'\n", path.data());
        return false;
    }
    const void *bytes = file.p;
    /* (the texts are given back: no name may point into them) */
    lex::identifiers_not_interned = 1;
    LexedText ours({text, size});
    LexedText theirs({static_cast<const char *>(bytes), file.n});
    lex::identifiers_not_interned = 0;
    return texts_compare(ours, theirs, listing);
}

/* what a front end is handed: kind, spacing, place, spelling and name of each
   token, and the names of the files */
static void tokens_hash(pp::Context &unit, bool only_counts, int listing)
{
    uint64_t hash = common::fnv1a_seed;
    unsigned long count = 0;
    static constexpr uint32_t longest = 1 << 16; /* others count as empty */
    List<char> spelled;
    pp::Ptok token{};
    for (pp::token_next(&unit, &token); token.kind != lex::LexTokenEof;
         pp::token_next(&unit, &token)) {
        count++;
        if (only_counts)
            continue;
        const std::array<unsigned char, 2> kind = {
            token.kind, static_cast<unsigned char>(
                            token.flags & (lex::LexTokenFlagLineStart |
                                           lex::LexTokenFlagSpaceBefore))};
        hash = common::hash_fnv1a(kind.data(), kind.size(), hash);
        hash = common::hash_fnv1a(&token.loc, sizeof(token.loc), hash);
        size_t size = 0;
        const char *spelling = "";
        if (token.len < longest) {
            spelled.resize_for_overwrite(token.len + 1);
            spelling = pp::token_spell(&token, spelled.data(), &size);
        }
        hash = common::hash_fnv1a(spelling, size, hash);
        if (token.kind == lex::LexTokenIdentifier)
            hash = common::hash_fnv1a(port::intern_ents[token.id].s,
                                      port::intern_ents[token.id].len, hash);
    }
    common::Owned<common::vector<const char *>> names;
    pp::file_names(&unit, &names, 0);
    for (const char *name : names)
        hash = common::hash_fnv1a(name, strlen(name) + 1, hash);
    dprintf(listing, "%016llx %lu\n", static_cast<unsigned long long>(hash),
            count);
}

bool tokens_inspect(const TokenInspection &asked, std::string_view directory,
                    pp::Context &unit, int listing)
{
    if (!asked.compared.empty()) {
        Storage storage;
        return tokens_compare(path_in(directory, asked.compared, storage), unit,
                              listing);
    }
    tokens_hash(unit, asked.counted, listing);
    return true;
}

} // namespace vroom
