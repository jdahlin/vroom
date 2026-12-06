/* vcc preprocessor: builtin macros and the __has_* queries */
#include <array>
#include "pp-internal.h"
#include <sys/stat.h>
#include "frontend/builtin-fold.h"
#include "ppdata.inc"
#include "ppdata-cxx-has.inc"
#define PPDATA_X86_HAS
#include "ppdata-x86.inc"
#define PPDATA_WIN64_HAS
#include "ppdata-win64.inc"

namespace pp
{

/* ---------------- builtin macros ---------------- */

VPRIV const pp::pp_context *file_context_current(const pp::Context *p)
{
    for (int d = p->context_depth - 1; d >= 0; d--)
        if (p->contexts[d].type == pp::PP_CONTEXT_FILE)
            return &p->contexts[d];
    return nullptr;
}

static void token_number_make(pp::Context *p, pp::ptok *t, unsigned long long v)
{
    char *b =
        static_cast<char *>(common::arena_alloc(&p->temporary_region, 40));
    int n = pp::unsigned_format(b, v);

    memset(b + n, 0, 16);
    t->s = b;
    t->len = static_cast<uint32_t>(n);
    t->kind = lex::LEX_TOKEN_NUMBER;
    t->id = 0;
    t->ctr = 0;
    t->flags &= ~(lex::LEX_TOKEN_FLAG_SPLICED | lex::LEX_TOKEN_FLAG_RAW_STRING |
                  pp::PP_TOKEN_FLAG_NO_EXPAND);
}

static void token_string_make(pp::Context *p, pp::ptok *t, const char *s,
                              size_t n)
{
    char *b = static_cast<char *>(
             common::arena_alloc(&p->temporary_region, 2 * n + 24)),
         *w = b;

    *w++ = '"';
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\\' || s[i] == '"')
            *w++ = '\\';
        *w++ = s[i];
    }
    *w++ = '"';
    memset(w, 0, 16);
    t->s = b;
    t->len = static_cast<uint32_t>(w - b);
    t->kind = lex::LEX_TOKEN_STRING;
    t->id = 0;
    t->ctr = 0;
    t->flags &= ~(lex::LEX_TOKEN_FLAG_SPLICED | lex::LEX_TOKEN_FLAG_RAW_STRING |
                  pp::PP_TOKEN_FLAG_NO_EXPAND);
}

/* put t back: it is read again next */
static void token_unread(pp::Context *p, const pp::ptok *t)
{
    auto *c = static_cast<pp::ptok *>(
        common::arena_alloc(&p->temporary_region, sizeof(pp::ptok)));

    *c = *t;
    pp::context_tokens_push(p, c, 1, 0, 0, 0);
}

/*
 * A header name after '(' (has_include) or in #include: "x" or <x> as
 * written, or else from macro-expanded tokens.  Returns false if malformed.
 */
VPRIV bool header_name_read(pp::Context *p, char *buf, size_t cap, size_t *len,
                            bool *angled, pp::ptok *t)
{
    size_t n = 0;
    bool expanded = false;

    if (t->kind == lex::LEX_TOKEN_IDENTIFIER) {
        pp::token_unread(p, t);
        pp::token_expanded_next(p, t);
        expanded = true;
    }
    if (t->kind == lex::LEX_TOKEN_STRING) {
        size_t l;
        const char *s = pp::token_spell(t, buf, &l);

        if (l < 2 || l - 2 >= cap)
            return false;
        memmove(buf, s + 1, l - 2);
        *len = l - 2;
        *angled = false;
        return true;
    }
    if (t->kind != lex::LEX_TOKEN_LESS)
        return false;
    {
        const pp::ptok lt = *t;
        bool contiguous = true;
        const char *prev_end = lt.s + lt.len;

        /* <...> written out is one header-name token: no expansion inside */
        for (;;) {
            if (expanded)
                pp::token_expanded_next(p, t);
            else
                pp::token_raw_next(p, t);
            if (t->kind == lex::LEX_TOKEN_EOF)
                return false;
            if (t->kind == lex::LEX_TOKEN_GREATER)
                break;
            if (n &&
                (t->flags & (lex::LEX_TOKEN_FLAG_SPACE_BEFORE |
                             lex::LEX_TOKEN_FLAG_LINE_START)) &&
                n < cap)
                buf[n++] = ' ';
            if (t->s < prev_end || t->s > prev_end + 256)
                contiguous = false;
            prev_end = t->s + t->len;
            if (n + t->len >= cap)
                return false;
            n = static_cast<size_t>(pp::token_spell_to(buf + n, t) - buf);
        }
        /* written in one piece in a file: take the text as is */
        if (contiguous && t->s > lt.s &&
            static_cast<size_t>(t->s - lt.s - 1) < cap) {
            n = static_cast<size_t>(t->s - lt.s - 1);
            memcpy(buf, lt.s + 1, n);
        }
    }
    *len = n;
    *angled = true;
    return true;
}

/* "(" ... ")" as one spelling, for the feature tests */
static bool feature_argument_read(pp::Context *p, char *buf, size_t cap,
                                  uint32_t loc)
{
    size_t n = 0;
    int depth = 0;
    pp::ptok t;

    pp::token_raw_next(p, &t);
    if (t.kind != lex::LEX_TOKEN_LEFT_PAREN) {
        PP_ERROR(p, loc, "missing '(' after feature-test macro");
        return false;
    }
    for (;;) {
        pp::token_raw_next(p, &t);
        if (t.kind == lex::LEX_TOKEN_EOF)
            return false;
        if (t.kind == lex::LEX_TOKEN_LEFT_PAREN)
            depth++;
        if (t.kind == lex::LEX_TOKEN_RIGHT_PAREN && !depth--)
            break;
        if (n + t.len + 1 >= cap)
            return false;
        n = static_cast<size_t>(pp::token_spell_to(buf + n, &t) - buf);
    }
    buf[n] = 0;
    return true;
}

/*
 * __has_constexpr_builtin for a builtin vcc implements: whether the language
 * folds it, as the fold table says (frontend/builtin-fold.h), so that the
 * answer is the evaluators' own and clang's table, which says what clang
 * folds, is left to the builtins vcc does not implement.  -1: not one of
 * those.
 */
static int constexpr_builtin_answer(pp::Context *p, const char *name)
{
    size_t length = strlen(name);
    int claim;

    claim = vfold_claim(name, length, p->options->cxx != 0);
    if (claim >= 0)
        return claim;
    if (pp::builtin_known && pp::builtin_known(name))
        return 0;
    return -1;
}

/* clang's calling conventions vcc does not have, where clang's tables say
   it does: preserve_none anywhere, preserve_most and preserve_all on Windows
   and WebAssembly (the attribute is an error there) */
static bool convention_not_had(const pp::Context *p, const char *name)
{
    if (!strncmp(name, "clang::", 7))
        name += 7;
    if (!strncmp(name, "__", 2))
        name += 2;
    if (strncmp(name, "preserve_", 9))
        return false;
    name += 9;
    if (!strncmp(name, "none", 4))
        return true;
    if (strncmp(name, "most", 4) && strncmp(name, "all", 3))
        return false;
    return p->options->target == pp::PP_WIN64 || PP_IS_WASM(p->options->target);
}

static int feature_query_answer(pp::Context *p, int b, const char *name,
                                uint32_t loc)
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static const char *const q[] = {
        [pp::PP_BUILTIN_HAS_ATTRIBUTE] = "__has_attribute",
        [pp::PP_BUILTIN_HAS_BUILTIN] = "__has_builtin",
        [pp::PP_BUILTIN_HAS_FEATURE] = "__has_feature",
        [pp::PP_BUILTIN_HAS_EXTENSION] = "__has_extension",
        [pp::PP_BUILTIN_HAS_C_ATTRIBUTE] = "__has_c_attribute",
        [pp::PP_BUILTIN_HAS_CPP_ATTRIBUTE] = "__has_cpp_attribute",
        [pp::PP_BUILTIN_HAS_DECLSPEC_ATTRIBUTE] = "__has_declspec_attribute",
        [pp::PP_BUILTIN_HAS_WARNING] = "__has_warning",
        [pp::PP_BUILTIN_HAS_CONSTEXPR_BUILTIN] = "__has_constexpr_builtin",
        [pp::PP_BUILTIN_IS_TARGET_ARCHITECTURE] = "__is_target_arch",
        [pp::PP_BUILTIN_IS_TARGET_OS] = "__is_target_os",
        [pp::PP_BUILTIN_IS_TARGET_VENDOR] = "__is_target_vendor",
        [pp::PP_BUILTIN_IS_TARGET_ENVIRONMENT] = "__is_target_environment",
        [pp::PP_BUILTIN_IS_TARGET_VARIANT_OS] = "__is_target_variant_os",
        [pp::PP_BUILTIN_IS_TARGET_VARIANT_ENVIRONMENT] =
            "__is_target_variant_environment",
        [pp::PP_BUILTIN_BUILDING_MODULE] = "__building_module",
    };

    size_t lo = 0, hi = sizeof(has_tab) / sizeof(has_tab[0]);

    if ((b == pp::PP_BUILTIN_HAS_ATTRIBUTE ||
         b == pp::PP_BUILTIN_HAS_C_ATTRIBUTE ||
         b == pp::PP_BUILTIN_HAS_CPP_ATTRIBUTE) &&
        pp::convention_not_had(p, name))
        return 0;
    if (b == pp::PP_BUILTIN_BUILDING_MODULE)
        return 0; /* no modules */
    if (b == pp::PP_BUILTIN_HAS_CONSTEXPR_BUILTIN) {
        int answer = pp::constexpr_builtin_answer(p, name);

        if (answer >= 0)
            return answer;
    }
    if (p->options->cxx && (p->options->target == pp::PP_LINUX_X86_64 ||
                            p->options->target == pp::PP_LINUX_AARCH64)) {
        /* C++: clang++'s answers for what libc++, json and doctest ask (gen-cxxpredef.py) */
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static const int col[27] = {[11] = 1, [14] = 2, [17] = 3,
                                    [20] = 4, [23] = 5, [26] = 6};
        int s = p->options->cxx == 98 ? 0 : col[p->options->cxx % 27],
            t = p->options->target == pp::PP_LINUX_AARCH64;
        size_t cl = 0, ch = sizeof(has_tab_cxx) / sizeof(has_tab_cxx[0]);

        while (cl < ch) {
            size_t mid = (cl + ch) / 2;
            int c = strcmp(has_tab_cxx[mid].q, q[b]);

            if (!c)
                c = strcmp(has_tab_cxx[mid].name, name);
            if (!c)
                return static_cast<int>(has_tab_cxx[mid].v[t][s]);
            if (c < 0)
                cl = mid + 1;
            else
                ch = mid;
        }
        if (b == pp::PP_BUILTIN_HAS_CPP_ATTRIBUTE ||
            b == pp::PP_BUILTIN_HAS_FEATURE ||
            b == pp::PP_BUILTIN_HAS_EXTENSION)
            return 0; /* these differ from C: the table has every nonzero answer */
    }
    if (PP_IS_X86_64(
            p->options
                ->target)) { /* its own table (gen-x86data.sh, gen-win64data.sh) */
        bool win = p->options->target == pp::PP_WIN64;
        size_t xl = 0,
               xh = win ? sizeof(has_tab_win64) / sizeof(has_tab_win64[0])
                        : sizeof(has_tab_x86) / sizeof(has_tab_x86[0]);

        while (xl < xh) {
            size_t mid = (xl + xh) / 2;
            const char *mq = win ? has_tab_win64[mid].q : has_tab_x86[mid].q,
                       *mn = win ? has_tab_win64[mid].name
                                 : has_tab_x86[mid].name;
            int c = strcmp(mq, q[b]);

            if (!c)
                c = strcmp(mn, name);
            if (!c) {
                if (win) {
                    return has_tab_win64[mid].v;
                } else {
                    return has_tab_x86[mid].v;
                }
            }
            if (c < 0)
                xl = mid + 1;
            else
                xh = mid;
        }
        lo = hi; /* not in the shared table either */
    }
    /* the table holds the nonzero answers, sorted by (query, name) */
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = strcmp(has_tab[mid].q, q[b]);

        if (!c)
            c = strcmp(has_tab[mid].name, name);
        if (!c) {
            int selected;
            if (p->options->target == pp::PP_WASM32) {
                selected = pp::PP_WASM64;
            } else {
                selected = p->options->target;
            }
            return has_tab[mid].v[selected];
        } /* wasm32 asks as wasm64 */
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    /* clang: the __is_target_* macros answer 1 too (AvailabilityInternal.h asks) */
    if (b == pp::PP_BUILTIN_HAS_BUILTIN && !strncmp(name, "__is_target_", 12))
        for (int k = pp::PP_BUILTIN_IS_TARGET_ARCHITECTURE;
             k <= pp::PP_BUILTIN_IS_TARGET_VARIANT_ENVIRONMENT; k++)
            if (!strcmp(name, q[k]))
                return 1;
    /* The frontend also knows target builtins absent from the reference tables. */
    if (b == pp::PP_BUILTIN_HAS_BUILTIN && pp::builtin_known) {
        const int target = p->options->target;
        if ((!strncmp(name, "__builtin_ia32_", 15) && !PP_IS_X86_64(target)) ||
            (!strncmp(name, "__builtin_arm_", 14) &&
             target != pp::PP_LINUX_AARCH64 && target != pp::PP_DARWIN))
            return 0;
        if (pp::builtin_known(name))
            return 1;
    }
    return 0;
}

int (*builtin_known)(const char *name);

/* -Wc2y-extensions (-pedantic): __COUNTER__; out of line, pp_builtin_macro_expand() is hot */
static __attribute__((noinline, cold)) void
counter_extension_warn(pp::Context *p, uint32_t loc)
{
    static const auto g =
        std::to_array<const char *const>({"pedantic", nullptr});
    pp::diag_info d = {.what = "warning",
                       .loc = loc,
                       .r = nullptr,
                       .nr = 0,
                       .fx = nullptr,
                       .nfx = 0,
                       .ms = "__COUNTER__",
                       .mlen = 11};

    if (pp::diag_warning_report(p, "c2y-extensions", false, g.data(), &d,
                                "'__COUNTER__' is a C2y extension"))
        PP_HEADER_CACHE_REGION_REJECT(p);
}

VPRIV int builtin_macro_expand(pp::Context *p, const pp::Macro *m, pp::ptok *t)
{
    uint8_t nf = t->flags & (lex::LEX_TOKEN_FLAG_LINE_START |
                             lex::LEX_TOKEN_FLAG_SPACE_BEFORE);
    const pp::pp_context *fc = pp::file_context_current(p);
    std::array<char, 4096> buf;

    switch (m->builtin) {
    case pp::PP_BUILTIN_LINE:
        pp::token_number_make(p, t, pp::location_line(p, t->loc));
        break;
    case pp::PP_BUILTIN_FILE: {
        uint32_t l, loc = t->loc;
        const char *s;

        if (loc < p->files[fc->file_index].location_base ||
            loc > p->files[fc->file_index].location_base +
                      p->files[fc->file_index].lex_file->size)
            loc = p->files[fc->file_index].location_base +
                  fc->lexed_tokens[fc->index ? fc->index - 1 : 0].off;
        s = pp::location_presumed_name(p, fc->file_index, loc, &l);
        pp::token_string_make(p, t, s, l);
        break;
    }
    case pp::PP_BUILTIN_FILE_NAME: {
        const pp::FileEntry *e = &p->files[fc->file_index];
        const char *s = e->name + e->name_length;

        while (s > e->name && s[-1] != '/')
            s--;
        pp::token_string_make(
            p, t, s, e->name_length - static_cast<size_t>(s - e->name));
        break;
    }
    case pp::PP_BUILTIN_BASE_FILE:
        PP_HEADER_CACHE_REGION_REJECT(p);
        pp::token_string_make(p, t, p->base_file_name,
                              p->base_file_name_length);
        break;
    case pp::PP_BUILTIN_COUNTER:
        if (p->options->nwargs &&
            pp::warning_is_possible(p, pp::PP_WARNING_C2Y)) [[unlikely]]
            pp::counter_extension_warn(
                p,
                t->loc); /* (the kernel's __UNIQUE_ID: keep the common case one test) */
        if (p->recording.on) {
            if (p->in_directive)
                PP_HEADER_CACHE_REGION_REJECT(
                    p); /* the value decides something */
            pp::token_number_make(p, t, p->counter_value);
            t->ctr = pp::header_cache_counter_provenance_new(
                p, p->counter_value, 0, t->len, 0);
            p->counter_value++;
        } else {
            pp::token_number_make(p, t, p->counter_value++);
        }
        break;
    case pp::PP_BUILTIN_FLT_EVAL_METHOD:
        /* clang: a builtin macro, 0 on every target vcc has (SSE on x86-64; -ffp-eval-method and
		   #pragma clang fp eval_method are not supported).  float.h's FLT_EVAL_METHOD names it. */
        pp::token_number_make(p, t, 0);
        break;
    case pp::PP_BUILTIN_INCLUDE_LEVEL:
        for (int i = 0; i < p->recording.level_count; i++)
            p->recording.levels[i].uses_level = 1;
        unsigned long long selected;
        if (p->file_context_count > 1) {
            selected = static_cast<unsigned>(p->file_context_count) - 1;
        } else {
            selected = 0;
        }
        pp::token_number_make(p, t, selected);
        break;
    case pp::PP_BUILTIN_DATE:
    case pp::PP_BUILTIN_TIME:
    case pp::PP_BUILTIN_TIMESTAMP: {
        time_t now;
        if (p->options->has_epoch) {
            now = static_cast<time_t>(p->options->epoch);
        } else {
            now = time(nullptr);
        }

        PP_HEADER_CACHE_REGION_REJECT(p);
        struct tm tm;
        struct stat st;

        /* clang: __TIMESTAMP__ is the current file's mtime */
        if (m->builtin == pp::PP_BUILTIN_TIMESTAMP && !p->options->has_epoch &&
            fc) {
            if (stat(p->files[fc->file_index].lex_file->path, &st) != 0) {
                pp::token_string_make(p, t, "??? ??? ?? ??:??:?? ????", 24);
                break;
            }
            now = st.st_mtime;
        }

        if (p->options->has_epoch) /* reproducible builds: UTC, as clang */
            gmtime_r(&now, &tm);
        else
            localtime_r(&now, &tm);
        const char *__format;
        if (m->builtin == pp::PP_BUILTIN_DATE) {
            __format = "%b %e %Y";
        } else if (m->builtin == pp::PP_BUILTIN_TIME) {
            __format = "%H:%M:%S";
        } else {
            __format = "%a %b %e %H:%M:%S %Y";
        }
        strftime(buf.data(), sizeof(buf), __format, &tm);
        pp::token_string_make(p, t, buf.data(), strlen(buf.data()));
        break;
    }
    case pp::PP_BUILTIN_PRAGMA: {
        pp::ptok s, r;
        size_t l;
        const char *sp;
        char *d;
        size_t dn = 0;

        if (p->argument_preexpansion)
            return 1; /* runs when the result is rescanned */
        pp::token_expanded_next(p, &r);
        pp::token_expanded_next(p, &s);
        if (r.kind != lex::LEX_TOKEN_LEFT_PAREN ||
            !pp::kind_is_string_literal(s.kind)) {
            PP_ERROR(p, t->loc, "_Pragma takes a parenthesized string literal");
            return 1;
        }
        if (s.ctr)
            PP_HEADER_CACHE_REGION_REJECT(p);
        pp::token_expanded_next(p, &r);
        if (r.kind != lex::LEX_TOKEN_RIGHT_PAREN)
            PP_ERROR(p, t->loc, "_Pragma takes a parenthesized string literal");
        {
            char tmp[s.len + 1];

            sp = pp::token_spell(&s, tmp, &l);
            while (l && *sp != '"') { /* encoding prefix */
                sp++;
                l--;
            }
            d = static_cast<char *>(
                common::arena_alloc(&p->temporary_region, l + 16));
            memcpy(d, "pragma ", 7);
            dn = 7;
            for (size_t i = 1; i + 1 < l; i++) {
                if (sp[i] == '\\' && (sp[i + 1] == '\\' || sp[i + 1] == '"'))
                    i++;
                d[dn++] = sp[i];
            }
        }
        if (pp::pragma_run(p, d, dn, t->loc, t, 0)) {
            t->flags = lex::LEX_TOKEN_FLAG_LINE_START;
            return 1;
        }
        return 0;
    }
    case pp::PP_BUILTIN_HAS_INCLUDE:
    case pp::PP_BUILTIN_HAS_INCLUDE_NEXT: {
        pp::ptok r;
        size_t n;
        bool angled;
        int32_t sd;
        const char *path;

        pp::token_raw_next(p, &r);
        if (r.kind != lex::LEX_TOKEN_LEFT_PAREN) {
            PP_ERROR(p, t->loc, "missing '(' after __has_include");
            return 1;
        }
        pp::token_raw_next(p, &r);
        if (!pp::header_name_read(p, buf.data(), sizeof(buf), &n, &angled,
                                  &r)) {
            PP_ERROR(p, t->loc, "invalid __has_include argument");
            return 1;
        }
        pp::token_raw_next(p, &r);
        if (r.kind != lex::LEX_TOKEN_RIGHT_PAREN)
            PP_ERROR(p, t->loc, "missing ')' after __has_include");
        {
            const lex::File *hf =
                pp::include_find(p, fc, buf.data(), n, angled,
                                 m->builtin == pp::PP_BUILTIN_HAS_INCLUDE_NEXT,
                                 &sd, &path, nullptr);

            if (hf && p->options->deps)
                pp::dependency_add(p, path,
                                   pp::include_system_kind(
                                       p, sd)); /* a dependency, as clang's */
            pp::token_number_make(p, t, hf != nullptr);
        }
        break;
    }
    case pp::PP_BUILTIN_HAS_EMBED:
        if (!p->in_directive) {
            PP_ERROR(
                p, t->loc,
                "'__has_embed' must be used within a preprocessing directive");
            return 1;
        }
        pp::token_number_make(p, t,
                              static_cast<unsigned long long>(
                                  pp::embed_has_query(p, fc, t->loc)));
        break;
    case pp::PP_BUILTIN_IS_IDENTIFIER:
        if (!pp::feature_argument_read(p, buf.data(), sizeof(buf), t->loc))
            return 1;
        pp::token_number_make(p, t, 1);
        break;
    default:
        if (!pp::feature_argument_read(p, buf.data(), sizeof(buf), t->loc)) {
            PP_ERROR(p, t->loc, "malformed feature test");
            return 1;
        }
        pp::token_number_make(
            p, t,
            static_cast<unsigned long long>(
                pp::feature_query_answer(p, m->builtin, buf.data(), t->loc)));
        break;
    }
    t->flags = (t->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                             lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
               nf;
    return 1;
}

} // namespace pp
