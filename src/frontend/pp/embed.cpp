/* vcc preprocessor: #embed (C23) and __has_embed: parameters, search, the file's bytes as integer literals */
#include "port/path.h"
#include "port/sync.h"
#include <array>
#include "common/literal.h"
#include <errno.h>
#include "pp-internal.h"
#include "port/file.h"

namespace pp
{

/* a #embed / __has_embed parameter list (after the file name) */
struct EmbedParameters {
    uint64_t limit, offset;
    bool has_limit, unknown, bad;
    const pp::Ptok *prefix, *suffix,
        *if_empty; /* prefix(), suffix(), if_empty() token lists */
    uint32_t prefix_count, suffix_count, if_empty_count;
};

/* the spelling of n (0..255): pp_embed_digit_spellings[4 n] */
static std::array<char, 256 * 4 + 16> embed_digit_spellings;
static port::Once embed_digits_once = PORT_ONCE_INIT;

static void embed_digits_init()
{
    for (int i = 0; i < 256; i++)
        snprintf(pp::embed_digit_spellings.data() + 4 * i, 4, "%d", i);
}

/* tokens up to the ')' that matches the '(' just read; the list is copied to tmp */
static bool embed_tokens_read(pp::Context *p, const pp::Ptok **out, uint32_t *n,
                              bool exp)
{
    std::array<pp::Ptok, 256> buf;
    pp::Ptok t;
    uint32_t k = 0;
    int depth = 0;

    for (;;) {
        if (exp)
            pp::token_expanded_next(p, &t);
        else
            pp::token_raw_next(p, &t);
        if (t.kind == lex::LexTokenEof)
            return false;
        if (t.kind == lex::LexTokenLeftParen)
            depth++;
        else if (t.kind == lex::LexTokenRightParen && depth-- == 0)
            break;
        if (k < 256)
            buf[k++] = t;
    }
    {
        auto *c = static_cast<pp::Ptok *>(common::arena_alloc(
            &p->temporary_region, (k ? k : 1) * sizeof(pp::Ptok)));

        memcpy(c, buf.data(), k * sizeof(pp::Ptok));
        *out = c, *n = k;
    }
    return true;
}

/* an integer parameter value: a number (after expansion) up to ')' */
static bool embed_integer_read(pp::Context *p, uint64_t *v)
{
    const pp::Ptok *l;
    uint32_t n;
    std::array<char, 64> s;

    if (!pp::embed_tokens_read(p, &l, &n, true))
        return false;
    if (n != 1 || l[0].kind != lex::LexTokenNumber || l[0].len >= sizeof s)
        return pp::if_tokens_evaluate(p, l, n,
                                      v); /* a constant expression (clang) */
    memcpy(s.data(), l[0].s, l[0].len), s[l[0].len] = 0;
    {
        char *e;
        size_t len = strlen(s.data());

        while (len && strchr("uUlL", s[len - 1]))
            s[--len] = 0;
        *v = strtoull(s.data(), &e, 0);
        return *e == 0;
    }
}

/* parameters until end (')' for __has_embed, the line's end for #embed); t: the first token after the name */
static void embed_parameters_read(pp::Context *p, pp::EmbedParameters *m,
                                  bool paren, uint32_t loc)
{
    pp::Ptok t;

    for (;;) {
        std::array<char, 64> nm;
        size_t nl = 0;

        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LexTokenEof ||
            (paren && t.kind == lex::LexTokenRightParen))
            return;
        if (t.kind != lex::LexTokenIdentifier || t.len >= 40) {
            m->bad = true;
            return;
        }
        memcpy(nm.data(), t.s, t.len), nl = t.len;
        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LexTokenColonColon ||
            t.kind == lex::LexTokenColon) { /* vendor::name */
            if (t.kind == lex::LexTokenColon)
                pp::token_expanded_next(p, &t);
            nm[nl++] = ':', nm[nl++] = ':';
            pp::token_expanded_next(p, &t);
            if (t.kind != lex::LexTokenIdentifier || nl + t.len >= sizeof nm) {
                m->bad = true;
                return;
            }
            memcpy(nm.data() + nl, t.s, t.len), nl += t.len;
            pp::token_expanded_next(p, &t);
        }
        nm[nl] = 0;
        /* __x__ is x */
        if (nl > 4 && nm[0] == '_' && nm[1] == '_' && nm[nl - 1] == '_' &&
            nm[nl - 2] == '_')
            memmove(nm.data(), nm.data() + 2, nl - 4), nm[nl - 4] = 0;
        if (t.kind != lex::LexTokenLeftParen) {
            m->bad = true;
            return;
        }
        if (!strcmp(nm.data(), "limit")) {
            m->has_limit =
                pp::embed_integer_read(p, &m->limit) || (m->bad = true, false);
        } else if (!strcmp(nm.data(), "clang::offset")) {
            if (!pp::embed_integer_read(p, &m->offset))
                m->bad = true;
        } else if (!strcmp(nm.data(), "prefix")) {
            if (!pp::embed_tokens_read(p, &m->prefix, &m->prefix_count, false))
                m->bad = true;
        } else if (!strcmp(nm.data(), "suffix")) {
            if (!pp::embed_tokens_read(p, &m->suffix, &m->suffix_count, false))
                m->bad = true;
        } else if (!strcmp(nm.data(), "if_empty")) {
            if (!pp::embed_tokens_read(p, &m->if_empty, &m->if_empty_count,
                                       false))
                m->bad = true;
        } else {
            const pp::Ptok *l;
            uint32_t n;

            if (!paren)
                PP_ERROR(p, loc, "unknown embed preprocessor parameter '%s'",
                         nm.data());
            m->unknown = true;
            if (!pp::embed_tokens_read(p, &l, &n, false)) {
                m->bad = true;
                return;
            }
        }
        if (m->bad)
            return;
    }
}

/* clang's #embed search: an absolute name; "x" in the includer's directory,
   then the working directory; finally --embed-dir in order (-I is not searched). */
static const lex::File *embed_file_find(pp::Context *p,
                                        const pp::PpContext *from,
                                        const char *name, size_t nlen,
                                        bool angled, const char **path)
{
    std::array<char, 4096> buf;
    const lex::File *f;
    const char *fp;
    const char *sl;
    size_t dl;

    if (nlen + 3 >= sizeof(buf))
        return nullptr;
    if (port::path_is_absolute(name)) {
        memcpy(buf.data(), name, nlen), buf[nlen] = 0;
        *path = pp::string_copy(p, buf.data(), nlen);
        return pp::path_try(p->options, buf.data(), nlen);
    }
    if (!angled) {
        if (from && from->lex_file != &p->builtin_file) {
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
    std::array<char, 8192> abs;
    port::FileStat st;
    size_t cl, l = strlen(path);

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

/* #embed: the file's bytes as a comma-separated list of integer literals */
VPRIV void embed_run(pp::Context *p, pp::PpContext *c, uint32_t b, uint32_t e,
                     uint32_t loc, uint32_t nloc)
{
    std::array<char, 4096> buf;
    size_t n = 0;
    bool angled = false, ok;
    const char *path;
    const lex::File *f;
    int d = p->context_depth;
    pp::Ptok t;
    uint32_t floc;
    pp::EmbedParameters m = {.limit = 0};
    uint64_t ob, on;
    port::FileMapping raw_;

    port::once(&pp::embed_digits_once, pp::embed_digits_init);
    if (!p->options->c23) {
        pp::DiagInfo di = {.what = "warning",
                           .loc = nloc,
                           .r = nullptr,
                           .nr = 0,
                           .fx = nullptr,
                           .nfx = 0,
                           .ms = nullptr,
                           .mlen = 0};

        pp::diag_warning_report(p, "c23-extensions", true, nullptr, &di,
                                "#embed is a C23 extension");
    }
    pp::context_directive_line_push(p, c, b, e);
    pp::token_raw_next(p, &t);
    floc = t.loc;
    p->in_directive++;
    ok = (t.kind == lex::LexTokenString || t.kind == lex::LexTokenLess ||
          t.kind == lex::LexTokenIdentifier) &&
         pp::header_name_read(p, buf.data(), sizeof(buf), &n, &angled, &t);
    if (ok)
        pp::embed_parameters_read(p, &m, false, loc);
    p->in_directive--;
    pp::context_pop_to(p, d);
    if (!ok) {
        PP_ERROR(p, loc, "expected \"FILENAME\" or <FILENAME>");
        return;
    }
    if (!n) {
        PP_ERROR(p, floc, "empty filename");
        return;
    }
    if (m.bad || m.unknown)
        return;
    f = pp::embed_file_find(p, c, buf.data(), n, angled, &path);
    if (!f) {
        pp::DiagInfo di = {.what = "fatal error",
                           .loc = floc,
                           .r = nullptr,
                           .nr = 0,
                           .fx = nullptr,
                           .nfx = 0,
                           .ms = nullptr,
                           .mlen = 0}; /* (clang: no range for #embed) */

        pp::diag_report_extended(p, &di, "'%.*s' file not found",
                                 static_cast<int>(n), buf.data());
        if (p->fatal_jump && !p->options->fatal_continue)
            longjmp(*p->fatal_jump, 1);
        return;
    }
    if (p->options->deps && !pp::embed_path_is_main(p, path))
        pp::dependency_add(p, path, false);
    if (!pp::embed_file_map(p, path, &raw_)) {
        pp::DiagInfo di = {.what = "fatal error",
                           .loc = floc,
                           .r = nullptr,
                           .nr = 0,
                           .fx = nullptr,
                           .nfx = 0,
                           .ms = nullptr,
                           .mlen = 0};

        pp::diag_report_extended(p, &di, "cannot open file '%s': %s", path,
                                 strerror(errno));
        if (p->fatal_jump && !p->options->fatal_continue)
            longjmp(*p->fatal_jump, 1);
        return;
    }
    pp::embed_range_compute(raw_.n, &m, &ob, &on);
    if (p->recording
            .level_count) /* the header cache does not record #embed's bytes: the open regions are not cached */
        p->recording.uncacheable_levels = p->recording.level_count;
    {
        uint64_t nt;
        if (on) {
            nt = m.prefix_count + 2 * on - 1 + m.suffix_count;
        } else {
            nt = m.if_empty_count;
        }
        pp::Ptok *o, *w;

        if (!nt) {
            port::file_unmap(&raw_);
            return;
        }
        o = w = static_cast<pp::Ptok *>(
            common::arena_alloc(&p->temporary_region, nt * sizeof(pp::Ptok)));
        if (on) {
            if (m.prefix_count) /* no prefix: m.pre is NULL, and memcpy's arguments are nonnull */
                memcpy(w, m.prefix, m.prefix_count * sizeof(pp::Ptok)),
                    w += m.prefix_count;
            /* C++: the bytes are the directive's, as clang's one annot_embed:
               no expression of its own (the front end's claims skip them) */
            uint8_t made = 0;

            if (p->options->cxx)
                made = pp::PpTokenFlagFromMacro;
            for (uint64_t i = 0; i < on; i++) {
                unsigned char v = raw_.p[ob + i];

                if (i) {
                    *w++ = VCC_LITERAL(pp::Ptok, ",", 1, 0, loc,
                                       lex::LexTokenComma, made, 0);
                }
                *w++ = VCC_LITERAL(
                    pp::Ptok, pp::embed_digit_spellings.data() + 4 * v,
                    (uint32_t)strlen(pp::embed_digit_spellings.data() + 4 * v),
                    0, loc, lex::LexTokenNumber,
                    (uint8_t)((i ? lex::LexTokenFlagSpaceBefore : 0) | made),
                    0);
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
VPRIV int embed_has_query(pp::Context *p, const pp::PpContext *fc, uint32_t loc)
{
    std::array<char, 4096> buf;
    size_t n;
    bool angled;
    const char *path;
    const lex::File *f;
    pp::Ptok r;
    pp::EmbedParameters m = {.limit = 0};
    uint64_t ob, on;

    pp::token_raw_next(p, &r);
    if (r.kind != lex::LexTokenLeftParen) {
        PP_ERROR(p, loc, "missing '(' after __has_embed");
        return 0;
    }
    pp::token_raw_next(p, &r);
    if (!pp::header_name_read(p, buf.data(), sizeof(buf), &n, &angled, &r)) {
        PP_ERROR(p, loc, "invalid __has_embed argument");
        return 0;
    }
    pp::embed_parameters_read(p, &m, true, loc);
    if (m.bad || m.unknown)
        return 0;
    f = pp::embed_file_find(p, fc, buf.data(), n, angled, &path);
    if (!f)
        return 0;
    if (p->options->deps && !pp::embed_path_is_main(p, path))
        pp::dependency_add(p, path, false);
    port::FileMapping raw_;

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
