/* vcc preprocessor: #embed (C23) and __has_embed: parameters, search, the file's bytes as integer literals */
module;

#include <setjmp.h>
#include "port/cpu.h"
#include <algorithm>
#include <array>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"
#include "port/sync.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* a #embed / __has_embed parameter list (after the file name) */
struct EmbedParameters {
    uint64_t limit, offset;
    bool has_limit, unknown, bad;
    const pp::Ptok *prefix, *suffix,
        *if_empty; /* prefix(), suffix(), if_empty() token lists */
    uint32_t prefix_count, suffix_count, if_empty_count;
    uint32_t line_end; /* #embed: where its line ends */
};

/* the spelling of n (0..255): pp_embed_digit_spellings[4 n]; a ',' after them */
static std::array<char, 256 * 4 + 16> embed_digit_spellings;
static port::Once embed_digits_once = PORT_ONCE_INIT;

static void embed_digits_init()
{
    for (int i = 0; i < 256; i++)
        snprintf(pp::embed_digit_spellings.data() + 4 * i, 4, "%d", i);
    pp::embed_digit_spellings[size_t{4} * 256] = ',';
}

/* a bracket not closed yet, and the one that closes it */
struct EmbedBracket {
    uint8_t closing;
    uint32_t loc;
};

static const char *bracket_spelling(uint8_t kind)
{
    switch (kind) {
    case lex::LexTokenRightSquare:
        return "]";
    case lex::LexTokenRightBrace:
        return "}";
    default:
        return ")";
    }
}

/* the bracket that closes one of kind `opening`, 0 when it opens none */
static uint8_t bracket_closing(uint8_t opening)
{
    switch (opening) {
    case lex::LexTokenLeftParen:
        return lex::LexTokenRightParen;
    case lex::LexTokenLeftSquare:
        return lex::LexTokenRightSquare;
    case lex::LexTokenLeftBrace:
        return lex::LexTokenRightBrace;
    default:
        return 0;
    }
}

/* where an error at t is reported: the end of a line has no token */
static uint32_t embed_error_location(const pp::EmbedParameters *m,
                                     const pp::Ptok *t)
{
    if (t->kind == lex::LexTokenEof && m->line_end)
        return m->line_end;
    return t->loc;
}

/* tokens up to the ')' that matches the '(' just read.  The brackets in them are balanced
   (C23 6.10.4.1, pp-balanced-token-sequence); as clang's, a [ or { the ')' cuts off is not an
   error */
static bool embed_tokens_read(pp::Context *p, const pp::EmbedParameters *m,
                              const pp::Ptok **out, uint32_t *n)
{
    common::Owned<common::vector<pp::Ptok>> tokens;
    common::Owned<common::vector<EmbedBracket>> open;
    uint32_t parentheses = 0;
    pp::Ptok t{};

    for (;;) {
        pp::token_raw_next(p, &t);
        if (t.kind == lex::LexTokenEof) {
            diag::report_at(&p->diagnostics, pp::embed_error_location(m, &t),
                            "error", "expected ')'");
            return false;
        }
        if (uint8_t closing = pp::bracket_closing(t.kind)) {
            open.push_back({.closing = closing, .loc = t.loc});
            if (t.kind == lex::LexTokenLeftParen)
                parentheses++;
        } else if (t.kind == lex::LexTokenRightParen && !parentheses) {
            break;
        } else if (t.kind == lex::LexTokenRightParen ||
                   t.kind == lex::LexTokenRightSquare ||
                   t.kind == lex::LexTokenRightBrace) {
            if (open.empty()) {
                diag::report_at(&p->diagnostics,
                                pp::embed_error_location(m, &t), "error",
                                "expected ')'");
                return false;
            }
            EmbedBracket last = open.back();
            open.pop_back();
            if (last.closing != t.kind) {
                diag::report_at(
                    &p->diagnostics, pp::embed_error_location(m, &t), "error",
                    "expected '%s'", pp::bracket_spelling(last.closing));
                return false;
            }
            if (t.kind == lex::LexTokenRightParen)
                parentheses--;
        }
        tokens.push_back(t);
    }
    auto *kept = static_cast<pp::Ptok *>(common::region_alloc(
        &p->temporary_region, (tokens.size() + 1) * sizeof(pp::Ptok)));
    std::copy(tokens.begin(), tokens.end(), kept);
    *out = kept;
    *n = tokens.size();
    return true;
}

/* limit's or clang::offset's value: a constant expression, not negative, and its ')' */
static bool embed_integer_read(pp::Context *p, const pp::EmbedParameters *m,
                               uint64_t *v)
{
    common::Owned<common::vector<pp::Ptok>> tokens;
    uint32_t depth = 0;
    pp::Ptok t{};
    bool negative = false;

    for (;;) {
        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LexTokenEof)
            break;
        if (t.kind == lex::LexTokenLeftParen)
            depth++;
        else if (t.kind == lex::LexTokenRightParen && depth-- == 0)
            break;
        else if (t.kind == lex::LexTokenIdentifier && t.id == cc::KW_defined) {
            diag::report_at(&p->diagnostics, t.loc, "error",
                            "'defined' cannot appear within this context");
            return false;
        }
        tokens.push_back(t);
    }
    if (tokens.empty()) {
        diag::report_at(&p->diagnostics, pp::embed_error_location(m, &t),
                        "error", "expected value in expression");
        return false;
    }
    if (t.kind == lex::LexTokenEof) {
        diag::report_at(&p->diagnostics, pp::embed_error_location(m, &t),
                        "error", "expected ')'");
        return false;
    }
    if (!pp::if_tokens_evaluate(p, tokens.data(), tokens.size(), v, &negative))
        return false;
    if (negative) {
        diag::report_at(&p->diagnostics, pp::embed_error_location(m, &t),
                        "error", "invalid value '%lld'; must be positive",
                        static_cast<long long>(*v));
        return false;
    }
    return true;
}

/* an identifier of a parameter's name, appended to the name; an error when t is none */
static bool embed_name_append(pp::Context *p, const pp::EmbedParameters *m,
                              const pp::Ptok *t, std::array<char, 128> *name,
                              size_t *length)
{
    if (t->kind != lex::LexTokenIdentifier) {
        diag::report_at(&p->diagnostics, pp::embed_error_location(m, t),
                        "error", "expected identifier");
        return false;
    }
    char *spelled = VALLOCA(char, t->len + 1);
    size_t written = 0;
    const char *s = pp::token_spell(t, spelled, &written);
    size_t taken = std::min<size_t>(written, name->size() - 1 - *length);

    memcpy(name->data() + *length, s, taken);
    *length += taken;
    (*name)[*length] = 0;
    return true;
}

/* parameters until end (')' for __has_embed, the line's end for #embed) */
static void embed_parameters_read(pp::Context *p, pp::EmbedParameters *m,
                                  bool paren)
{
    struct TokenParameter {
        const char *name{};
        const pp::Ptok **tokens{};
        uint32_t *count{};
        bool seen = false;
    };
    std::array lists = {
        TokenParameter{
            .name = "prefix", .tokens = &m->prefix, .count = &m->prefix_count},
        TokenParameter{
            .name = "suffix", .tokens = &m->suffix, .count = &m->suffix_count},
        TokenParameter{.name = "if_empty",
                       .tokens = &m->if_empty,
                       .count = &m->if_empty_count},
    };
    bool offset_seen = false;
    bool ahead = false; /* t is the next parameter's first token already */
    pp::Ptok t{};

    m->bad = true; /* until the end is reached */
    for (;;) {
        std::array<char, 128> written{};
        size_t length = 0;

        if (!ahead)
            pp::token_expanded_next(p, &t);
        ahead = false;
        if (t.kind == lex::LexTokenEof ||
            (paren && t.kind == lex::LexTokenRightParen)) {
            m->bad = false;
            return;
        }
        uint32_t loc = t.loc;

        if (!pp::embed_name_append(p, m, &t, &written, &length))
            return;
        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LexTokenColonColon ||
            t.kind == lex::LexTokenColon) { /* vendor::name */
            if (t.kind == lex::LexTokenColon)
                pp::token_expanded_next(p, &t);
            if (length + 2 < written.size())
                memcpy(written.data() + length, "::", 3), length += 2;
            pp::token_expanded_next(p, &t);
            if (!pp::embed_name_append(p, m, &t, &written, &length))
                return;
            pp::token_expanded_next(p, &t);
        }
        /* __x__ is x */
        std::string_view name{written.data(), length};

        if (length > 4 && name.starts_with("__") && name.ends_with("__")) {
            name.remove_prefix(2);
            name.remove_suffix(2);
        }
        bool limit = name == "limit", offset = name == "clang::offset";
        TokenParameter *list = nullptr;

        for (TokenParameter &one : lists)
            if (name == one.name)
                list = &one;
        if (!limit && !offset && !list) {
            m->unknown = true;
            if (!paren) {
                diag::report_at(&p->diagnostics, loc, "error",
                                "unknown embed preprocessor parameter '%s'",
                                written.data());
                return;
            }
            /* (__has_embed answers 0 for one, with a value or without) */
            const pp::Ptok *ignored = nullptr;
            uint32_t ignored_count = 0;

            if (t.kind != lex::LexTokenLeftParen)
                ahead = true;
            else if (!pp::embed_tokens_read(p, m, &ignored, &ignored_count))
                return;
            continue;
        }
        if ((limit && m->has_limit) || (offset && offset_seen) ||
            (list && list->seen))
            diag::report_at(
                &p->diagnostics, pp::embed_error_location(m, &t), "error",
                "cannot specify parameter '%s' twice in the same '#embed' "
                "directive",
                written.data());
        if (t.kind != lex::LexTokenLeftParen) {
            diag::report_at(&p->diagnostics, pp::embed_error_location(m, &t),
                            "error", "expected '%s'", "(");
            return;
        }
        if (limit) {
            if (!pp::embed_integer_read(p, m, &m->limit))
                return;
            m->has_limit = true;
        } else if (offset) {
            if (!pp::embed_integer_read(p, m, &m->offset))
                return;
            offset_seen = true;
        } else {
            if (!pp::embed_tokens_read(p, m, list->tokens, list->count))
                return;
            list->seen = true;
        }
    }
}

/* clang's #embed search: an absolute name; "x" in the includer's directory,
   then the working directory; finally --embed-dir in order (-I is not searched). */
static const lex::File *embed_file_find(pp::Context *p,
                                        const pp::PpContext *from,
                                        const char *name, size_t nlen,
                                        bool angled, const char **path)
{
    std::array<char, 4096> buf{};
    const lex::File *f = nullptr;
    const char *fp = nullptr;
    const char *sl = nullptr;
    size_t dl = 0;

    if (nlen + 3 >= sizeof(buf))
        return nullptr;
    if (port::path_is_absolute(name)) {
        memcpy(buf.data(), name, nlen), buf[nlen] = 0;
        *path = pp::string_copy(p, buf.data(), nlen);
        return pp::path_try(p->options, buf.data(), nlen);
    }
    if (!angled) {
        if (from && from->lex_file != p->builtin_file) {
            fp = from->spelled_path;
        } else {
            fp = "./";
        }
        sl = port::path_last_separator(fp);
        if (sl) {
            dl = static_cast<size_t>(sl - fp) + 1;
        } else {
            dl = 0;
        }
        if (!sl && fp[0])
            fp = "./", dl = 2;
        if (dl + nlen + 1 < sizeof(buf)) {
            memcpy(buf.data(), fp, dl), memcpy(buf.data() + dl, name, nlen),
                buf[dl + nlen] = 0;
            if ((f = pp::path_try(p->options, buf.data(), dl + nlen))) {
                *path = pp::string_copy(p, buf.data(), dl + nlen);
                return f;
            }
        }
        /* In particular, __FILE__ may already contain the relative directory
		 * of the source. Retrying it under that directory would double it. */
        memcpy(buf.data(), name, nlen), buf[nlen] = 0;
        if ((f = pp::path_try(p->options, buf.data(), nlen))) {
            *path = pp::string_copy(p, buf.data(), nlen);
            return f;
        }
    }
    for (int k = 0; k < p->options->nedirs; k++) { /* --embed-dir, in order */
        const char *d = p->options->edirs[k];
        size_t l = strlen(d);

        if (l + nlen + 2 >= sizeof(buf))
            continue;
        memcpy(buf.data(), d, l);
        if (l && buf[l - 1] != '/')
            buf[l++] = '/';
        memcpy(buf.data() + l, name, nlen), l += nlen, buf[l] = 0;
        if ((f = pp::path_try(p->options, buf.data(), l))) {
            *path = pp::string_copy(p, buf.data(), l);
            return f;
        }
    }
    return nullptr;
}

/* path names the main file (clang lists it once in -M) */
static bool embed_path_is_main(const pp::Context *p, const char *path)
{
    const char *m = p->options->main;

    if (!m)
        return false;
    while (path[0] == '.' && path[1] == '/')
        path += 2;
    while (m[0] == '.' && m[1] == '/')
        m += 2;
    return !strcmp(path, m);
}

/* the file's bytes as they are on disk: the lexer's copy (pp_embed_file_find) has a BOM
   blanked and, in C23, the separators of numbers removed */
static bool embed_file_map(const pp::Context *p, const char *path,
                           port::FileMapping *m)
{
    std::array<char, 8192> abs{};
    port::FileStat st{};
    size_t cl = 0, l = strlen(path);

    if (p->options->cwd && !port::path_is_absolute(path)) {
        cl = strlen(p->options->cwd);
        if (cl + l + 2 > sizeof(abs))
            return false;
        memcpy(abs.data(), p->options->cwd, cl);
        abs[cl] = '/';
        memcpy(abs.data() + cl + 1, path, l + 1);
        path = abs.data();
    }
    return port::file_map(path, m, &st);
}

/* the bytes #embed takes from a file of sz bytes: [*b, *b + *n) */
static void embed_range_compute(uint64_t sz, const pp::EmbedParameters *m,
                                uint64_t *b, uint64_t *n)
{

    if (m->offset < sz) {
        *b = m->offset;
    } else {
        *b = sz;
    }
    *n = sz - *b;
    if (m->has_limit && m->limit < *n)
        *n = m->limit;
}

void embed_runs(pp::Context *p, bool on)
{
    p->embed_runs = on;
}

Ptok embed_token(const uint8_t *b, uint64_t i, uint32_t loc)
{
    port::once(&pp::embed_digits_once, pp::embed_digits_init);
    if (i % 2)
        return VCC_LITERAL(pp::Ptok, pp::embed_digit_spellings.data() + 4 * 256,
                           1, 0, loc, lex::LexTokenComma, 0, 0);
    const char *digits =
        pp::embed_digit_spellings.data() + size_t{4} * b[i / 2];

    return VCC_LITERAL(pp::Ptok, digits, (uint32_t)strlen(digits), 0, loc,
                       lex::LexTokenNumber,
                       (uint8_t)(i ? lex::LexTokenFlagSpaceBefore : 0), 0);
}

bool embed_spells(const char *s)
{
    return s >= pp::embed_digit_spellings.data() &&
           s < pp::embed_digit_spellings.data() +
                   pp::embed_digit_spellings.size();
}

/* #embed: the file's bytes as a comma-separated list of integer literals */
void embed_run(pp::Context *p, pp::PpContext *c, uint32_t b, uint32_t e,
               uint32_t loc, uint32_t nloc)
{
    std::array<char, 4096> buf{};
    size_t n = 0;
    bool angled = false, ok = false;
    const char *path = nullptr;
    const lex::File *f = nullptr;
    int d = p->context_depth;
    pp::Ptok t{};
    uint32_t floc = 0;
    pp::EmbedParameters m = {.limit = 0};
    uint64_t ob = 0, on = 0;
    port::FileMapping raw_{};

    if (!p->options->c23) {
        diag::Info di = {.what = "warning", .loc = nloc};

        diag::warning_report(&p->diagnostics,
                             diag::extension_warning_of("c23-extensions"), &di,
                             "#embed is a C23 extension");
    }
    pp::context_directive_line_push(p, c, b, e);
    pp::token_raw_next(p, &t);
    floc = t.loc;
    p->in_directive++;
    ok = (t.kind == lex::LexTokenString || t.kind == lex::LexTokenLess ||
          t.kind == lex::LexTokenIdentifier) &&
         pp::header_name_read(p, buf.data(), sizeof(buf), &n, &angled, &t);
    if (e > b) {
        const lex::Token &last = c->lexed_tokens[e - 1];
        m.line_end = c->location + last.off + last.len;
    }
    if (ok)
        pp::embed_parameters_read(p, &m, false);
    p->in_directive--;
    pp::context_pop_to(p, d);
    if (!ok) {
        diag::report_at(&p->diagnostics, loc, "error",
                        "expected \"FILENAME\" or <FILENAME>");
        return;
    }
    if (!n) {
        diag::report_at(&p->diagnostics, floc, "error", "empty filename");
        return;
    }
    if (m.bad || m.unknown)
        return;
    f = pp::embed_file_find(p, c, buf.data(), n, angled, &path);
    if (!f) {
        diag::Info di = {.what = "fatal error",
                         .loc = floc}; /* (clang: no range for #embed) */

        diag::report_extended(&p->diagnostics, &di, "'%.*s' file not found",
                              static_cast<int>(n), buf.data());
        if (p->diagnostics.fatal_jump && !p->options->fatal_continue)
            longjmp(*p->diagnostics.fatal_jump, 1);
        return;
    }
    if (p->options->deps && !pp::embed_path_is_main(p, path))
        pp::dependency_add(p, path, false);
    if (p->prefix && !pp::embed_path_is_main(p, path)) [[unlikely]]
        pp::prefix_named(p, c, path, false);
    if (!pp::embed_file_map(p, path, &raw_)) {
        diag::Info di = {.what = "fatal error", .loc = floc};

        diag::report_extended(&p->diagnostics, &di, "cannot open file '%s': %s",
                              path, strerror(errno));
        if (p->diagnostics.fatal_jump && !p->options->fatal_continue)
            longjmp(*p->diagnostics.fatal_jump, 1);
        return;
    }
    pp::embed_range_compute(raw_.n, &m, &ob, &on);
    if (p->recording
            .level_count) /* the header cache does not record #embed's bytes: the open regions are not cached */
        p->recording.uncacheable_levels = p->recording.level_count;
    /* (a macro's argument is made of tokens) */
    if (p->embed_runs && on > 1 && on <= UINT32_MAX && !m.prefix_count &&
        !m.suffix_count && !p->collecting_arguments) {
        auto *bytes =
            static_cast<char *>(common::region_alloc(&p->temporary_region, on));
        auto *run = static_cast<pp::Ptok *>(
            common::region_alloc(&p->temporary_region, sizeof(pp::Ptok)));

        memcpy(bytes, raw_.p + ob, on);
        port::file_unmap(&raw_);
        *run = {.s = bytes,
                .len = static_cast<uint32_t>(on),
                .id = 0,
                .loc = loc,
                .kind = pp::PpTokenKindEmbedRun,
                .flags = pp::PpTokenFlagFromMacro,
                .ctr = 0};
        pp::context_tokens_push(p, run, 1, 0, 0, 0);
        return;
    }
    {
        uint64_t nt = 0;
        if (on) {
            nt = m.prefix_count + 2 * on - 1 + m.suffix_count;
        } else {
            nt = m.if_empty_count;
        }
        pp::Ptok *o = nullptr, *w = nullptr;

        if (!nt) {
            port::file_unmap(&raw_);
            return;
        }
        o = w = static_cast<pp::Ptok *>(
            common::region_alloc(&p->temporary_region, nt * sizeof(pp::Ptok)));
        if (on) {
            if (m.prefix_count) /* no prefix: m.pre is NULL, and memcpy's arguments are nonnull */
                memcpy(w, m.prefix, m.prefix_count * sizeof(pp::Ptok)),
                    w += m.prefix_count;
            /* C++: the bytes are the directive's, as clang's one annot_embed:
               no expression of its own (the front end's claims skip them) */
            uint8_t made = 0;

            if (p->options->cxx)
                made = pp::PpTokenFlagFromMacro;
            for (uint64_t i = 0; i < 2 * on - 1; i++) {
                *w = pp::embed_token(raw_.p + ob, i, loc);
                w++->flags |= made;
            }
            w[-1].flags |= pp::PpTokenFlagEmbedEnd;
            if (m.suffix_count)
                memcpy(w, m.suffix, m.suffix_count * sizeof(pp::Ptok)),
                    w += m.suffix_count;
        } else {
            memcpy(w, m.if_empty, m.if_empty_count * sizeof(pp::Ptok)),
                w += m.if_empty_count;
        }
        w[-1].flags |= pp::PpTokenFlagEmbedEnd;
        port::file_unmap(&raw_);
        if (!on) {
            p->embed_tail = 1;
        } else if (m.suffix_count) {
            p->embed_tail = 2;
        } else {
            p->embed_tail = 0;
        } /* markers left: 2 bytes then suffix, 1 if_empty/suffix */
        pp::context_tokens_push(p, o, static_cast<uint32_t>(w - o), 0, 0, 0);
    }
}

/* __has_embed( name params ): 0 not found (or an unknown parameter), 1 found, 2 empty */
int embed_has_query(pp::Context *p, const pp::PpContext *fc, uint32_t loc)
{
    std::array<char, 4096> buf{};
    size_t n = 0;
    bool angled = false;
    const char *path = nullptr;
    const lex::File *f = nullptr;
    pp::Ptok r{};
    pp::EmbedParameters m = {.limit = 0};
    uint64_t ob = 0, on = 0;

    pp::token_raw_next(p, &r);
    if (r.kind != lex::LexTokenLeftParen) {
        diag::report_at(&p->diagnostics, loc, "error",
                        "missing '(' after __has_embed");
        return 0;
    }
    pp::token_raw_next(p, &r);
    if (!pp::header_name_read(p, buf.data(), sizeof(buf), &n, &angled, &r)) {
        diag::report_at(&p->diagnostics, loc, "error",
                        "invalid __has_embed argument");
        return 0;
    }
    pp::embed_parameters_read(p, &m, true);
    if (m.bad || m.unknown)
        return 0;
    f = pp::embed_file_find(p, fc, buf.data(), n, angled, &path);
    if (!f)
        return 0;
    if (p->options->deps && !pp::embed_path_is_main(p, path))
        pp::dependency_add(p, path, false);
    if (p->prefix && !pp::embed_path_is_main(p, path)) [[unlikely]]
        pp::prefix_named(p, fc, path, false);
    port::FileMapping raw_{};

    if (!pp::embed_file_map(p, path, &raw_))
        return 0;
    pp::embed_range_compute(raw_.n, &m, &ob, &on);
    port::file_unmap(&raw_);
    if (on) {
        return 1;
    }
    return 2;
}

} // namespace pp

} // extern "C++"
