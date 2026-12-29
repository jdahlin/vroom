/* vcc preprocessor: -Winvalid-utf8 (-pedantic), a comment with bytes that are
   not UTF-8.  Read from the file's text when a stretch of it is done, and only
   when the warning can be given: the lexer passes comments without looking */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common/attributes.h"
#include "common/bytes.h"
#include "common/utf8.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* at the byte `at` of c's file */
static void invalid_comment_warn(pp::Context *p, const pp::PpContext *c,
                                 uint32_t at)
{
    static constexpr std::array<const char *, 2> groups = {"pedantic", nullptr};
    diag::Info d = {.what = "warning",
                    .loc = c->location + at,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = nullptr,
                    .mlen = 0};
    if (diag::warning_report(&p->diagnostics, "invalid-utf8", false,
                             groups.data(), &d, "invalid UTF-8 in comment"))
        header_cache_region_reject(p,
                                   __LINE__); /* (a replay would not say it) */
}

/* whether the byte `at` of c's file is in no token.  Outside a comment only
   white space is, so such a byte that is not ASCII is in one */
static bool is_between_tokens(const pp::PpContext *c, uint32_t at)
{
    uint32_t low = 0, high = c->lex_file->ntok;
    while (low < high) { /* the first token that ends after `at` */
        const uint32_t middle = low + (high - low) / 2;
        const lex::Token &token = c->lexed_tokens[middle];
        if (token.off + token.len <= at)
            low = middle + 1;
        else
            high = middle;
    }
    return low == c->lex_file->ntok || c->lexed_tokens[low].off > at;
}

VNOINLINE VCOLD void comment_encoding_check(pp::Context *p,
                                            const pp::PpContext *c, uint32_t to,
                                            uint32_t next)
{
    const void *source = c->source;
    const auto *text = static_cast<const unsigned char *>(source);
    uint32_t &checked = p->files[c->file_index].comments_checked;
    bool is_reported = false; /* one warning for bytes in a row, as clang */
    for (uint32_t i = checked; i < to;) {
        /* (most text is ASCII: eight bytes at a time) */
        if (to - i >= 8 &&
            !(vbytes_load_u64(text + i) & 0x8080'8080'8080'8080)) {
            is_reported = false;
            i += 8;
            continue;
        }
        if (text[i] < 0x80) {
            is_reported = false;
            i++;
            continue;
        }
        uint32_t code_point = 0;
        const uint32_t length =
            common::utf8_decode(text + i, to - i, &code_point);
        if (length) {
            is_reported = false;
            i += length;
            continue;
        }
        if (!is_reported && is_between_tokens(c, i))
            invalid_comment_warn(p, c, i);
        is_reported = true;
        i++;
    }
    checked = next;
}

void comment_encoding_skip(pp::Context *p, const pp::PpContext *c,
                           uint32_t after, uint32_t before)
{
    const lex::Token &last = c->lexed_tokens[after];
    const char *from = pp::comment_line_end(c->source + last.off + last.len);
    pp::comment_encoding_check(p, c, static_cast<uint32_t>(from - c->source),
                               c->lexed_tokens[before].off);
}

} // namespace pp

} // extern "C++"
