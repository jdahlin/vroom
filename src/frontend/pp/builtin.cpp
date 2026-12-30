/* vcc preprocessor: builtin macros and the __has_* queries */
module;

#include "frontend/builtin-fold.h"
#include "port/cpu.h"
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"
#include "frontend/pp/pp.h"
#include "frontend/warning-group-names.h"
#include "frontend/attribute-names.h"
#include "ppdata.h"
#include "ppdata-x86.h"
#include "ppdata-win64.h"
#include "ppdata-wasm.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* strcmp's sign, in a constant expression */
constexpr int has_name_order(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

/* the answer tables are bisected: each sorted by (q, name), no pair twice */
template <typename Row, size_t N>
constexpr bool has_table_sorted(const std::array<Row, N> &table)
{
    for (size_t i = 1; i < N; i++) {
        int order = has_name_order(table[i - 1].q, table[i].q);

        if (!order)
            order = has_name_order(table[i - 1].name, table[i].name);
        if (order >= 0)
            return false;
    }
    return true;
}
static_assert(has_table_sorted(pp::has_table));
static_assert(has_table_sorted(pp::has_table_x86));
static_assert(has_table_sorted(pp::has_table_win64));
static_assert(has_table_sorted(pp::has_table_wasm));

/* ---------------- builtin macros ---------------- */

const pp::PpContext *file_context_current(const pp::Context *p)
{
    for (int d = p->context_depth - 1; d >= 0; d--)
        if (p->contexts[d].type == pp::PpContextFile)
            return &p->contexts[d];
    return nullptr;
}

static void token_number_make(pp::Context *p, pp::Ptok *t, unsigned long long v)
{
    char *b =
        static_cast<char *>(common::region_alloc(&p->temporary_region, 40));
    int n = pp::unsigned_format(b, v);

    memset(b + n, 0, 16);
    t->s = b;
    t->len = static_cast<uint32_t>(n);
    t->kind = lex::LexTokenNumber;
    t->id = 0;
    t->ctr = 0;
    t->flags &= ~(lex::LexTokenFlagSpliced | lex::LexTokenFlagRawString |
                  pp::PpTokenFlagNoExpand);
    t->flags |= pp::PpTokenFlagFromMacro; /* a builtin macro's value */
}

/* a feature test's answer: clang writes a version (201907L) as a long */
static void token_answer_make(pp::Context *p, pp::Ptok *t, unsigned long long v)
{
    pp::token_number_make(p, t, v);
    if (v > 1) {
        char *end = const_cast<char *>(t->s) + t->len;

        *end = 'L';
        t->len++;
    }
}

static void token_string_make(pp::Context *p, pp::Ptok *t, const char *s,
                              size_t n)
{
    char *b = static_cast<char *>(
             common::region_alloc(&p->temporary_region, 2 * n + 24)),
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
    t->kind = lex::LexTokenString;
    t->id = 0;
    t->ctr = 0;
    t->flags &= ~(lex::LexTokenFlagSpliced | lex::LexTokenFlagRawString |
                  pp::PpTokenFlagNoExpand);
    t->flags |= pp::PpTokenFlagFromMacro;
}

/* put t back: it is read again next */
static void token_unread(pp::Context *p, const pp::Ptok *t)
{
    auto *c = static_cast<pp::Ptok *>(
        common::region_alloc(&p->temporary_region, sizeof(pp::Ptok)));

    *c = *t;
    pp::context_tokens_push(p, c, 1, 0, 0, 0);
}

/*
 * A header name after '(' (has_include) or in #include: "x" or <x> as
 * written, or else from macro-expanded tokens.  Returns false if malformed.
 */
bool header_name_read(pp::Context *p, char *buf, size_t cap, size_t *len,
                      bool *angled, pp::Ptok *t)
{
    size_t n = 0;
    bool expanded = false;

    if (t->kind == lex::LexTokenIdentifier) {
        pp::token_unread(p, t);
        pp::token_expanded_next(p, t);
        expanded = true;
    }
    if (t->kind == lex::LexTokenString) {
        size_t l = 0;
        const char *s = pp::token_spell(t, buf, &l);

        if (l < 2 || l - 2 >= cap)
            return false;
        memmove(buf, s + 1, l - 2);
        *len = l - 2;
        *angled = false;
        return true;
    }
    if (t->kind != lex::LexTokenLess)
        return false;
    {
        const pp::Ptok lt = *t;
        bool contiguous = true;
        const char *prev_end = lt.s + lt.len;

        /* <...> written out is one header-name token: no expansion inside */
        for (;;) {
            if (expanded)
                pp::token_expanded_next(p, t);
            else
                pp::token_raw_next(p, t);
            if (t->kind == lex::LexTokenEof)
                return false;
            if (t->kind == lex::LexTokenGreater)
                break;
            if (n &&
                (t->flags &
                 (lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagLineStart)) &&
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
                                  uint32_t loc, bool identifier, bool expanded)
{
    const char *bad = nullptr;
    bool first = true;
    size_t n = 0;
    int depth = 0;
    pp::Ptok t{};

    pp::token_raw_next(p, &t);
    if (t.kind != lex::LexTokenLeftParen) {
        diag::report_at(&p->diagnostics, loc, "error",
                        "missing '(' after feature-test macro");
        return false;
    }
    for (;;) {
        if (expanded)
            pp::token_expanded_next(p, &t);
        else
            pp::token_raw_next(p, &t);
        if (t.kind == lex::LexTokenEof)
            return false;
        if (t.kind == lex::LexTokenLeftParen)
            depth++;
        if (t.kind == lex::LexTokenRightParen && !depth--)
            break;
        if (identifier && !bad) {
            if (first && t.kind != lex::LexTokenIdentifier)
                bad = "builtin feature check macro requires a parenthesized "
                      "identifier";
            else if (!depth && t.kind == lex::LexTokenComma)
                bad = "too many arguments provided to function-like macro "
                      "invocation";
            if (bad)
                diag::report_at(&p->diagnostics, t.loc, "error", "%s", bad);
        }
        first = false;
        if (n + t.len + 1 >= cap)
            return false;
        n = static_cast<size_t>(pp::token_spell_to(buf + n, &t) - buf);
    }
    if (bad) /* clang: the answer is 0 */
        n = 0;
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
    int claim = 0;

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
    return pp::target_is_windows(p->options->target) ||
           pp::target_is_wasm(p->options->target);
}

/* [ext:clang_feature_checks] __has_warning: whether `operand`, the string
   literals as spelled, is "-W" and one of clang's warning groups */
static int warning_answer(pp::Context *p, const char *operand, uint32_t loc)
{
    std::array<char, 128> option{};
    size_t n = 0;

    if (*operand != '"') {
        diag::report_at(&p->diagnostics, loc, "error",
                        "expected string literal in '__has_warning'");
        return 0;
    }
    for (; *operand && n + 1 < option.size(); operand++)
        if (*operand != '"' && *operand != ' ')
            option[n++] = *operand;
    if (option[0] != '-' || option[1] != 'W')
        return 0;
    for (const char *group : frontend::warning_group_names)
        if (!strcmp(group, option.data() + 2))
            return 1;
    return 0;
}

static int feature_query_answer(pp::Context *p, int b, const char *name,
                                uint32_t loc)
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto q =
        common::indexed_table<const char *, (pp::PpBuiltinBuildingModule) + 1>(
            {{pp::PpBuiltinHasAttribute, "__has_attribute"},
             {pp::PpBuiltinHasBuiltin, "__has_builtin"},
             {pp::PpBuiltinHasFeature, "__has_feature"},
             {pp::PpBuiltinHasExtension, "__has_extension"},
             {pp::PpBuiltinHasCAttribute, "__has_c_attribute"},
             {pp::PpBuiltinHasCppAttribute, "__has_cpp_attribute"},
             {pp::PpBuiltinHasDeclspecAttribute, "__has_declspec_attribute"},
             {pp::PpBuiltinHasWarning, "__has_warning"},
             {pp::PpBuiltinHasConstexprBuiltin, "__has_constexpr_builtin"},
             {pp::PpBuiltinIsTargetArchitecture, "__is_target_arch"},
             {pp::PpBuiltinIsTargetOs, "__is_target_os"},
             {pp::PpBuiltinIsTargetVendor, "__is_target_vendor"},
             {pp::PpBuiltinIsTargetEnvironment, "__is_target_environment"},
             {pp::PpBuiltinIsTargetVariantOs, "__is_target_variant_os"},
             {pp::PpBuiltinIsTargetVariantEnvironment,
              "__is_target_variant_environment"},
             {pp::PpBuiltinBuildingModule, "__building_module"}});

    size_t lo = 0, hi = pp::has_table.size();

    /* C++: what the front end implements, not C's tables */
    if (p->options->cxx && p->options->cxx_feature &&
        b >= pp::PpBuiltinHasAttribute &&
        b <= pp::PpBuiltinHasConstexprBuiltin && b != pp::PpBuiltinHasWarning)
        return static_cast<int>(
            p->options->cxx_feature(p->options, q[b], name));
    if (b == pp::PpBuiltinHasAttribute || b == pp::PpBuiltinHasCAttribute ||
        b == pp::PpBuiltinHasCppAttribute) {
        if (pp::convention_not_had(p, name))
            return 0;
        auto query = frontend::AttributeQuery::C;
        if (b == pp::PpBuiltinHasAttribute)
            query = frontend::AttributeQuery::Gnu;
        return static_cast<int>(
            frontend::attribute_answer(query, name, p->options->target));
    }
    if (b == pp::PpBuiltinBuildingModule)
        return 0; /* no modules */
    if (b == pp::PpBuiltinHasWarning)
        return pp::warning_answer(p, name, loc);
    if (b >= pp::PpBuiltinIsTargetArchitecture &&
        b <= pp::PpBuiltinIsTargetVariantEnvironment)
        return pp::target_query_answer(p->options, b, name);
    if (b == pp::PpBuiltinHasConstexprBuiltin) {
        int answer = pp::constexpr_builtin_answer(p, name);

        if (answer >= 0)
            return answer;
    }
    if (pp::target_is_x86_64(p->options->target) ||
        pp::target_is_wasm(
            p->options
                ->target)) { /* its own table (gen-x86data.sh, gen-win64data.sh, gen-wasmdata.sh) */
        const pp::HasTargetAnswer *table = pp::has_table_x86.data();
        size_t xl = 0, xh = pp::has_table_x86.size();
        if (p->options->target == pp::PpWin64) {
            table = pp::has_table_win64.data();
            xh = pp::has_table_win64.size();
        } else if (pp::target_is_wasm(p->options->target)) {
            table = pp::has_table_wasm.data();
            xh = pp::has_table_wasm.size();
        }

        while (xl < xh) {
            size_t mid = (xl + xh) / 2;
            int c = strcmp(table[mid].q, q[b]);

            if (!c)
                c = strcmp(table[mid].name, name);
            if (!c)
                return table[mid].v;
            if (c < 0)
                xl = mid + 1;
            else
                xh = mid;
        }
        lo = hi; /* not in the shared table either */
    }
    /* (Windows on arm64: arm64 Linux's column, the nearest of those the table has) */
    auto column = static_cast<size_t>(p->options->target);
    if (p->options->target == pp::PpWinArm64)
        column = pp::PpLinuxAarch64;
    /* the table holds the nonzero answers, sorted by (query, name) */
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = strcmp(pp::has_table[mid].q, q[b]);

        if (!c)
            c = strcmp(pp::has_table[mid].name, name);
        if (!c) {
            return pp::has_table[mid].v[column];
        }
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    /* clang: the __is_target_* macros answer 1 too (AvailabilityInternal.h asks) */
    if (b == pp::PpBuiltinHasBuiltin && !strncmp(name, "__is_target_", 12))
        for (int k = pp::PpBuiltinIsTargetArchitecture;
             k <= pp::PpBuiltinIsTargetVariantEnvironment; k++)
            if (!strcmp(name, q[k]))
                return 1;
    /* The frontend also knows target builtins absent from the reference tables. */
    if (b == pp::PpBuiltinHasBuiltin && pp::builtin_known) {
        const int target = p->options->target;
        if ((!strncmp(name, "__builtin_ia32_", 15) &&
             !pp::target_is_x86_64(target)) ||
            (!strncmp(name, "__builtin_arm_", 14) &&
             !pp::target_is_arm64(target)) ||
            (!strncmp(name, "__builtin_wasm_", 15) &&
             !pp::target_is_wasm(target)))
            return 0;
        if (pp::builtin_known(name))
            return 1;
    }
    return 0;
}

int (*builtin_known)(const char *name);

/* -Wc2y-extensions (-pedantic): __COUNTER__; out of line, pp_builtin_macro_expand() is hot */
static VNOINLINE VCOLD void counter_extension_warn(pp::Context *p, uint32_t loc)
{
    static const auto g =
        std::to_array<const char *const>({"pedantic", nullptr});
    diag::Info d = {.what = "warning",
                    .loc = loc,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = "__COUNTER__",
                    .mlen = 11};

    if (diag::warning_report(&p->diagnostics, "c2y-extensions", false, g.data(),
                             &d, "'__COUNTER__' is a C2y extension"))
        pp::header_cache_region_reject(p, __LINE__);
}

int builtin_macro_expand(pp::Context *p, const pp::Macro *m, pp::Ptok *t)
{
    uint8_t nf =
        t->flags & (lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore);
    const pp::PpContext *fc = pp::file_context_current(p);
    std::array<char, 4096> buf;

    switch (m->builtin) {
    case pp::PpBuiltinLine:
        pp::token_number_make(p, t, pp::location_line(p, t->loc));
        break;
    case pp::PpBuiltinFile: {
        uint32_t l = 0, loc = t->loc;
        const char *s = nullptr;

        if (loc < p->files[fc->file_index].location_base ||
            loc > p->files[fc->file_index].location_base +
                      p->files[fc->file_index].lex_file->size)
            loc = p->files[fc->file_index].location_base +
                  fc->lexed_tokens[fc->index ? fc->index - 1 : 0].off;
        if (p->prefix) [[unlikely]]
            pp::prefix_path_read(p, loc);
        s = pp::location_presumed_name(p, fc->file_index, loc, &l);
        pp::token_string_make(p, t, s, l);
        break;
    }
    case pp::PpBuiltinFileName: {
        const pp::FileEntry *e = &p->files[fc->file_index];
        const char *s = e->name + e->name_length;

        while (s > e->name && s[-1] != '/')
            s--;
        pp::token_string_make(
            p, t, s, e->name_length - static_cast<size_t>(s - e->name));
        break;
    }
    case pp::PpBuiltinBaseFile:
        pp::header_cache_region_reject(p, __LINE__);
        p->time_or_main_named = true;
        pp::token_string_make(p, t, p->base_file_name,
                              p->base_file_name_length);
        break;
    case pp::PpBuiltinCounter:
        if (!p->options->warnings.empty() &&
            pp::warning_is_possible(p, pp::PpWarningC2y)) [[unlikely]]
            pp::counter_extension_warn(
                p,
                t->loc); /* (the kernel's __UNIQUE_ID: keep the common case one test) */
        if (p->recording.on) {
            if (p->in_directive)
                pp::header_cache_region_reject(
                    p, __LINE__); /* the value decides something */
            pp::token_number_make(p, t, p->counter_value);
            t->ctr = pp::header_cache_counter_provenance_new(
                p, p->counter_value, 0, t->len, 0);
            p->counter_value++;
        } else {
            pp::token_number_make(p, t, p->counter_value++);
        }
        break;
    case pp::PpBuiltinFltEvalMethod:
        /* clang: a builtin macro, 0 on every target vcc has (SSE on x86-64; -ffp-eval-method and
		   #pragma clang fp eval_method are not supported).  float.h's FLT_EVAL_METHOD names it. */
        pp::token_number_make(p, t, 0);
        break;
    case pp::PpBuiltinIncludeLevel:
        for (int i = 0; i < p->recording.level_count; i++)
            p->recording.levels[i].uses_level = 1;
        pp::token_number_make(
            p, t,
            p->file_context_count > 1
                ? static_cast<unsigned>(p->file_context_count) - 1
                : 0);
        break;
    case pp::PpBuiltinDate:
    case pp::PpBuiltinTime:
    case pp::PpBuiltinTimestamp: {
        time_t now = 0;
        p->time_or_main_named = true;
        if (p->options->has_epoch) {
            now = static_cast<time_t>(p->options->epoch);
        } else {
            now = time(nullptr);
        }

        pp::header_cache_region_reject(p, __LINE__);
        struct tm tm{};
        port::FileStat st{};

        /* clang: __TIMESTAMP__ is the current file's mtime */
        if (m->builtin == pp::PpBuiltinTimestamp && !p->options->has_epoch &&
            fc) {
            if (port::path_stat(p->files[fc->file_index].lex_file->path, &st) !=
                0) {
                pp::token_string_make(p, t, "??? ??? ?? ??:??:?? ????", 24);
                break;
            }
            now = st.st_mtim.tv_sec;
        }

        if (p->options->has_epoch) /* reproducible builds: UTC, as clang */
            gmtime_r(&now, &tm);
        else
            localtime_r(&now, &tm);
        const char *__format = nullptr;
        if (m->builtin == pp::PpBuiltinDate) {
            __format = "%b %e %Y";
        } else if (m->builtin == pp::PpBuiltinTime) {
            __format = "%H:%M:%S";
        } else {
            __format = "%a %b %e %H:%M:%S %Y";
        }
        strftime(buf.data(), sizeof(buf), __format, &tm);
        pp::token_string_make(p, t, buf.data(), strlen(buf.data()));
        break;
    }
    case pp::PpBuiltinPragma: {
        pp::Ptok s{}, r{};
        size_t l = 0;
        const char *sp = nullptr;
        char *d = nullptr;
        size_t dn = 0;

        if (p->argument_preexpansion)
            return 1; /* runs when the result is rescanned */
        pp::token_expanded_next(p, &r);
        pp::token_expanded_next(p, &s);
        if (r.kind != lex::LexTokenLeftParen ||
            !pp::kind_is_string_literal(s.kind)) {
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "_Pragma takes a parenthesized string literal");
            return 1;
        }
        if (s.ctr)
            pp::header_cache_region_reject(p, __LINE__);
        pp::token_expanded_next(p, &r);
        if (r.kind != lex::LexTokenRightParen)
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "_Pragma takes a parenthesized string literal");
        {
            char *tmp = VALLOCA(char, s.len + 1);

            sp = pp::token_spell(&s, tmp, &l);
            while (l && *sp != '"') { /* encoding prefix */
                sp++;
                l--;
            }
            d = static_cast<char *>(
                common::region_alloc(&p->temporary_region, l + 16));
            memcpy(d, "pragma ", 7);
            dn = 7;
            for (size_t i = 1; i + 1 < l; i++) {
                if (sp[i] == '\\' && (sp[i + 1] == '\\' || sp[i + 1] == '"'))
                    i++;
                d[dn++] = sp[i];
            }
        }
        if (pp::pragma_run(p, d, dn, t->loc, t, 0)) {
            t->flags = lex::LexTokenFlagLineStart;
            return 1;
        }
        return 0;
    }
    case pp::PpBuiltinMicrosoftPragma: {
        /* [ext:microsoft_pragma_operator] __pragma(tokens): a #pragma's */
        std::array<char, 8192> text{"pragma "};
        size_t n = 7;
        unsigned depth = 0;
        pp::Ptok r{};

        if (p->argument_preexpansion)
            return 1; /* runs when the result is rescanned */
        pp::token_expanded_next(p, &r);
        if (r.kind != lex::LexTokenLeftParen) {
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "expected '(' after '__pragma'");
            return 1;
        }
        for (;;) {
            pp::token_raw_next(p, &r);
            if (r.kind == lex::LexTokenEof) {
                diag::report_at(&p->diagnostics, t->loc, "error",
                                "unterminated __pragma");
                return 1;
            }
            if (r.kind == lex::LexTokenLeftParen)
                depth++;
            else if (r.kind == lex::LexTokenRightParen && !depth--)
                break;
            char *tmp = VALLOCA(char, r.len + 1);
            size_t l = 0;
            const char *sp = pp::token_spell(&r, tmp, &l);

            if (n + l + 1 >= text.size()) {
                diag::report_at(&p->diagnostics, t->loc, "error",
                                "__pragma is too long");
                return 1;
            }
            if (n > 7 && (r.flags & lex::LexTokenFlagSpaceBefore))
                text[n++] = ' ';
            memcpy(text.data() + n, sp, l);
            n += l;
        }
        char *d = static_cast<char *>(
            common::region_alloc(&p->temporary_region, n + 16));

        memcpy(d, text.data(), n);
        if (pp::pragma_run(p, d, n, t->loc, t, 0)) {
            t->flags = lex::LexTokenFlagLineStart;
            return 1;
        }
        return 0;
    }
    case pp::PpBuiltinHasInclude:
    case pp::PpBuiltinHasIncludeNext: {
        pp::Ptok r{};
        size_t n = 0;
        bool angled = false;
        int32_t sd = 0;
        const char *path = nullptr;

        pp::token_raw_next(p, &r);
        if (r.kind != lex::LexTokenLeftParen) {
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "missing '(' after __has_include");
            return 1;
        }
        pp::token_raw_next(p, &r);
        if (!pp::header_name_read(p, buf.data(), sizeof(buf), &n, &angled,
                                  &r)) {
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "invalid __has_include argument");
            return 1;
        }
        pp::token_raw_next(p, &r);
        if (r.kind != lex::LexTokenRightParen)
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "missing ')' after __has_include");
        if (p->prefix && m->builtin == pp::PpBuiltinHasIncludeNext) [[unlikely]]
            pp::prefix_asks_next(p);
        {
            const lex::File *hf = pp::include_find(
                p, fc, buf.data(), n, angled,
                m->builtin == pp::PpBuiltinHasIncludeNext, &sd, &path, nullptr);

            if (hf) {
                const uint8_t sys = pp::include_system_kind(p, sd);
                if (p->options->deps) /* a dependency, as clang's */
                    pp::dependency_add(p, path, sys);
                if (p->prefix) [[unlikely]]
                    pp::prefix_named(p, fc, path, sys);
            }
            pp::token_number_make(p, t, hf != nullptr);
        }
        break;
    }
    case pp::PpBuiltinHasEmbed:
        if (!p->in_directive) {
            diag::report_at(
                &p->diagnostics, t->loc, "error",
                "'__has_embed' must be used within a preprocessing directive");
            return 1;
        }
        pp::token_number_make(p, t,
                              static_cast<unsigned long long>(
                                  pp::embed_has_query(p, fc, t->loc)));
        break;
    case pp::PpBuiltinIsIdentifier:
        if (!pp::feature_argument_read(p, buf.data(), sizeof(buf), t->loc,
                                       false, false))
            return 1;
        pp::token_number_make(p, t, 1);
        break;
    default:
        /* (clang expands macros in the operand of these two alone) */
        if (!pp::feature_argument_read(
                p, buf.data(), sizeof(buf), t->loc,
                m->builtin != pp::PpBuiltinHasWarning,
                m->builtin == pp::PpBuiltinHasCppAttribute ||
                    m->builtin == pp::PpBuiltinHasCAttribute)) {
            diag::report_at(&p->diagnostics, t->loc, "error",
                            "malformed feature test");
            return 1;
        }
        pp::token_answer_make(
            p, t,
            static_cast<unsigned long long>(
                pp::feature_query_answer(p, m->builtin, buf.data(), t->loc)));
        break;
    }
    t->flags = (t->flags &
                ~(lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore)) |
               nf;
    return 1;
}

} // namespace pp

} // extern "C++"
