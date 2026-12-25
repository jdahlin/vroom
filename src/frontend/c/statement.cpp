/* vcc front end: statements (asm statements and switch checks included) */
#include <algorithm>
#include <array>
#include "common/attributes.h"
#include "common/literal.h"
#include "cc-internal.h"
#include "frontend/assembly-constraint.h"
#include <ctype.h>

namespace cc
{

/* ---------------- statements ---------------- */

CC_PRIVATE uint32_t label_reference(cc::Context *c, uint32_t name, uint32_t loc)
{
    uint32_t l = cc::scope_get(c->ldir, name);

    if (l)
        return l;
    l = c->nlabel++;
    memset(&c->labels[l], 0, sizeof(Label));
    c->labels[l].name = name;
    c->labels[l].loc = loc;
    c->labels[l].shadow = 0;
    *cc::scope_slot(c, c->ldir, name) = l;
    return l;
}

CC_PRIVATE uint32_t statement_new(cc::Context *c, int op, uint32_t loc,
                                  uint32_t a, uint32_t b, uint32_t cc_)
{
    uint32_t n = cc::node_new(c, op, cc::type_basic(cc::AstTypeVoid), loc);

    AST_NODE(n)->a = a, AST_NODE(n)->b = b, AST_NODE(n)->c = cc_;
    return n;
}

/* -Wparentheses: "if (x = 1)" */
static void statement_assignment_condition_warn(cc::Context *c, uint32_t e)
{
    if (AST_NODE(e)->op == cc::AstNodeAssign && !AST_NODE(e)->aux &&
        !(AST_NODE(e)->flags &
          (cc::AstNodeFlagParenthesized | cc::AstNodeFlagFromMacro |
           cc::AstNodeFlagError))) {
        uint32_t op = AST_NODE(e)->loc;
        diag::Span r[2] = {cc::node_range(c, AST_NODE(e)->a),
                           cc::node_range(c, AST_NODE(e)->b)};
        diag::Span all = {.b = r[0].b, .e = r[1].e};
        diag::Fixit p2[2] = {
            {.b = all.b, .e = all.b, .s = "(", .app = diag::ApplicabilityMaybe},
            {.b = all.e,
             .e = all.e,
             .s = ")",
             .app = diag::ApplicabilityMaybe}};
        diag::Fixit eq = {
            .b = op, .e = op + 1, .s = "==", .app = diag::ApplicabilityMaybe};

        if (cc::report_warning(c, "parentheses", true, cc::warning_group_all,
                               op, &all, 1, nullptr, 0,
                               "using the result of an assignment as a "
                               "condition without parentheses")) {
            diag::Info d1 = {.what = "note",
                             .loc = op,
                             .r = nullptr,
                             .nr = 0,
                             .fx = p2,
                             .nfx = 2,
                             .ms = nullptr,
                             .mlen = 0},
                       d2 = {.what = "note",
                             .loc = op,
                             .r = nullptr,
                             .nr = 0,
                             .fx = &eq,
                             .nfx = 1,
                             .ms = nullptr,
                             .mlen = 0};

            diag::report_extended(pp::diagnostics(c->p), &d1,
                                  "place parentheses around the assignment to "
                                  "silence this warning");
            diag::report_extended(
                pp::diagnostics(c->p), &d2,
                "use '==' to turn this assignment into an equality comparison");
        }
    }
}

/* Large switches are checked with a sorted interval sweep, rather than a
 * quadratic scan at every label. Keep the small-switch diagnostic order. */
struct SwitchCaseOrder {
    cc::SwitchCase v;
    uint32_t index;
};

/* whether a sorts before b: by low value, then source order */
static bool statement_case_before(const cc::SwitchCaseOrder &a,
                                  const cc::SwitchCaseOrder &b)
{
    if (a.v.lo != b.v.lo)
        return a.v.lo < b.v.lo;
    return a.index < b.index;
}

static void statement_switch_duplicates_check(cc::Context *c)
{
    uint32_t n = c->cases.size() - c->case_base, count = 0;
    cc::SwitchCaseOrder *a = nullptr, *high = nullptr;

    if (n <= 64)
        return;
    a = static_cast<cc::SwitchCaseOrder *>(
        cc::heap_allocate(c, n * sizeof(*a)));
    for (uint32_t i = 0; i < n; i++) {
        cc::SwitchCase v = c->cases[c->case_base + i];

        if (v.lo <= v.hi)
            a[count++] = VCC_LITERAL(cc::SwitchCaseOrder, v, i);
    }
    std::sort(a, a + count, cc::statement_case_before);
    if (!count)
        return;
    high = &a[0];
    for (uint32_t i = 1; i < count; i++) {
        cc::SwitchCaseOrder *cur = &a[i];

        if (cur->v.lo <= high->v.hi) {
            cc::SwitchCaseOrder *later = nullptr;
            if (cur->index > high->index) {
                later = cur;
            } else {
                later = high;
            }
            cc::SwitchCaseOrder *prior = nullptr;
            if (later == cur) {
                prior = high;
            } else {
                prior = cur;
            }

            if (later->index >= 64) {
                char b[48];

                snprintf(b, sizeof b, "%lld",
                         static_cast<long long>(cur->v.lo));
                cc::report(c, "error", later->v.loc, nullptr, 0, nullptr, 0,
                           later->v.lo == later->v.hi &&
                                   prior->v.lo == prior->v.hi
                               ? "duplicate case value '%s'"
                               : "duplicate case value '%s' in case range",
                           b);
                cc::report_note(c, prior->v.loc, "previous case defined here");
            }
        }
        if (cur->v.hi > high->v.hi)
            high = cur;
    }
}

/* -Wswitch: "enumeration value 'CC_COMPLEX_BINARY' not handled in switch" (no default label) */
static void statement_switch_enum_warn(cc::Context *c, cc::AstQualifiedType et,
                                       uint32_t cnd)
{
    const cc::Tag *t = &c->types.tags[AST_TYPE(c, et)->aux];
    std::array<uint32_t, 3> miss{};
    uint32_t nmiss = 0;
    char b[512];
    size_t k = 0;

    for (uint32_t i = 0; i < t->nenum; i++) {
        const cc::Sym *y = &c->syms[c->lists[t->enums + i]];
        bool seen = false;

        for (uint32_t j = c->case_base; j < c->cases.size() && !seen; j++)
            seen = c->cases[j].lo <= y->val && y->val <= c->cases[j].hi;
        /* an enumerator repeating an earlier one's value counts once */
        for (uint32_t j = 0; j < i && !seen; j++)
            seen = c->syms[c->lists[t->enums + j]].val == y->val;
        if (!seen) {
            if (nmiss < 3)
                miss[nmiss] = c->lists[t->enums + i];
            nmiss++;
        }
    }
    if (!nmiss)
        return;
    for (uint32_t i = 0; i < nmiss && i < 3; i++) {
        const char *sep = nullptr;
        if (i == 0) {
            sep = "";
        } else if (nmiss == 2) {
            sep = " and ";
        } else if ((i == 2 && nmiss == 3)) {
            sep = ", and ";
        } else {
            sep = ", ";
        }

        k +=
            static_cast<size_t>(snprintf(b + k, sizeof(b) - k, "%s'%.*s'", sep,
                                         CC_IDENTIFIER(c->syms[miss[i]].name)));
        if (k >= sizeof(b))
            return;
    }
    if (nmiss > 3)
        snprintf(b + k, sizeof(b) - k, ", and %u more", nmiss - 3);
    {
        diag::Span r = cc::node_range(c, cnd);

        const char *selected = nullptr;
        if (nmiss > 1) {
            selected = "s";
        } else {
            selected = "";
        }
        cc::report_warning(
            c, "switch", true, cc::warning_group_all, r.b, nullptr, 0, nullptr,
            0, "enumeration value%s %s not handled in switch", selected, b);
    }
}

static uint32_t statement_condition_parse(cc::Context *c, const char *kw)
{
    uint32_t e = 0, open = cc::tok(c)->loc;

    if (!cc::token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
        cc::token_expect_left_paren_fail(c, kw);
    cc::next(c);
    e = cc::conversion_decay(c, cc::expr(c));
    cc::statement_assignment_condition_warn(c, e);
    cc::token_expect_close(c, lex::LexTokenRightParen, open, e);
    return cc::condition_scalar(c, e, "statement");
}

static uint32_t asm_string_parse(cc::Context *c)
{
    return cc::attribute_string_parse(c, 0);
}

/* whether s is prefix then a decimal number in [0, limit] */
static bool asm_register_numbered(const char *s, const char *prefix, int limit)
{
    size_t n = strlen(prefix);

    if (strncmp(s, prefix, n) != 0 || !s[n])
        return false;
    int v = 0;
    for (const char *p = s + n; *p; p++) {
        if (*p < '0' || *p > '9' || v > limit)
            return false;
        v = v * 10 + (*p - '0');
    }
    return v <= limit;
}

/* whether the target has a register of this name, as clang's
   isValidGCCRegisterName answers (a register variable's, a clobber's);
   a number is an index, taken whatever it is */
CC_PRIVATE bool asm_register_name_is_known(cc::Context *c, const char *s)
{
    if (*s == '%' || *s == '#')
        s++;
    if (!*s)
        return false;
    if (strspn(s, "0123456789") == strlen(s))
        return true;
    if (!CC_X86_64(c)) {
        static const auto names = std::to_array<const char *const>(
            {"sp", "wsp", "fp", "lr", "za", "zt0"});
        static const struct {
            const char *prefix;
            int limit;
        } numbered[] = {
            {.prefix = "x", .limit = 31},  {.prefix = "w", .limit = 31},
            {.prefix = "r", .limit = 30},  {.prefix = "v", .limit = 31},
            {.prefix = "d", .limit = 31},  {.prefix = "s", .limit = 31},
            {.prefix = "q", .limit = 31},  {.prefix = "h", .limit = 31},
            {.prefix = "b", .limit = 31},  {.prefix = "z", .limit = 31},
            {.prefix = "pn", .limit = 15}, {.prefix = "p", .limit = 15}};

        for (const char *n : names)
            if (!strcmp(s, n))
                return true;
        for (const auto &r : numbered)
            if (asm_register_numbered(s, r.prefix, r.limit))
                return true;
        return false;
    }
    static const auto names = std::to_array<const char *const>(
        {"ax",  "bx",   "cx",    "dx",   "si",   "di",      "bp",   "sp",
         "eax", "ebx",  "ecx",   "edx",  "esi",  "edi",     "ebp",  "esp",
         "rax", "rbx",  "rcx",   "rdx",  "rsi",  "rdi",     "rbp",  "rsp",
         "al",  "bl",   "cl",    "dl",   "ah",   "bh",      "ch",   "dh",
         "st",  "argp", "flags", "fpsr", "fpcr", "dirflag", "frame"});
    static const struct {
        const char *prefix;
        int limit;
    } numbered[] = {
        {.prefix = "xmm", .limit = 31}, {.prefix = "ymm", .limit = 31},
        {.prefix = "zmm", .limit = 31}, {.prefix = "mm", .limit = 7},
        {.prefix = "k", .limit = 7},    {.prefix = "cr", .limit = 8},
        {.prefix = "dr", .limit = 7},   {.prefix = "tmm", .limit = 7},
        {.prefix = "bnd", .limit = 3}};

    for (const char *n : names)
        if (!strcmp(s, n))
            return true;
    for (const auto &r : numbered)
        if (asm_register_numbered(s, r.prefix, r.limit))
            return true;
    if (!strncmp(s, "st(", 3) && s[3] >= '0' && s[3] <= '7' && s[4] == ')' &&
        !s[5])
        return true;
    /* r8-r31, and their d, w and b parts */
    if (s[0] != 'r')
        return false;
    std::array<char, 8> part = {0};
    size_t n = strlen(s);
    if (n > 2 && n < sizeof part &&
        (s[n - 1] == 'd' || s[n - 1] == 'w' || s[n - 1] == 'b')) {
        memcpy(part.data(), s, n - 1);
        s = part.data();
    }
    return asm_register_numbered(s, "r", 31) && strcmp(s, "r0") != 0 &&
           !(s[1] >= '0' && s[1] <= '7' && !s[2]);
}

/* whether operand constraint s of an input names an output: a number or
   "[name]" of one that is not read too ("+"); one that names none is taken */
static bool asm_matching_is_valid(cc::Context *c, const char *s,
                                  const cc::IdList &outs)
{
    for (; *s; s++) {
        size_t output = outs.size() / 3;

        if (*s == '#') {
            s += strcspn(s, ",") - 1;
            continue;
        }
        if (s[0] == 'Y' && s[1] == '2') { /* (x86-64's "Y2") */
            s++;
            continue;
        }
        if (*s == '[') {
            size_t length = strcspn(s + 1, "]");
            for (size_t k = 0; k < outs.size(); k += 3) {
                const common::Vident *name = &common::intern_ents[outs[k]];
                if (outs[k] && name->len == length &&
                    !memcmp(name->s, s + 1, length))
                    output = k / 3;
            }
            s += length + 1;
        } else if (*s >= '0' && *s <= '9') {
            output = 0;
            for (; *s >= '0' && *s <= '9' && output < outs.size(); s++)
                output = output * 10 + static_cast<size_t>(*s - '0');
            s--;
        } else {
            continue;
        }
        if (output >= outs.size() / 3)
            return false;
        uint32_t constraint = outs[3 * output + 1];
        if (constraint && *c->strs[constraint - 1].s == '+')
            return false;
    }
    return true;
}

/* outs: the outputs before an input's list, null for the outputs' own */
static void asm_operands_parse(cc::Context *c, cc::IdList *ops,
                               const cc::IdList *outs, bool *invalid)
{
    if (cc::token_is(c, lex::LexTokenColon) ||
        cc::token_is(c, lex::LexTokenColonColon) ||
        cc::token_is(c, lex::LexTokenRightParen))
        return;
    const bool out = !outs;
    for (;;) {
        uint32_t name = 0, cons = 0, e = 0;

        if (cc::token_accept(c, lex::LexTokenLeftSquare)) {
            if (cc::token_is(c, lex::LexTokenIdentifier))
                name = cc::tok(c)->id;
            cc::next(c);
            cc::token_expect(c, lex::LexTokenRightSquare, "']'");
        }
        uint32_t cons_loc = cc::tok(c)->loc;

        cons = cc::asm_string_parse(c);
        if (cons && !*invalid &&
            (!frontend::assembly_constraint_is_valid(
                 CC_X86_64(c), c->strs[cons - 1].s, out) ||
             (outs &&
              !cc::asm_matching_is_valid(c, c->strs[cons - 1].s, *outs)))) {
            *invalid = true; /* (clang: one per statement) */
            if (out)
                cc::report_error(c, cons_loc,
                                 "invalid output constraint '%s' in asm",
                                 c->strs[cons - 1].s);
            else
                cc::report_error(c, cons_loc,
                                 "invalid input constraint '%s' in asm",
                                 c->strs[cons - 1].s);
        }
        cc::token_expect(c, lex::LexTokenLeftParen, "'('");
        e = cc::expr(c);
        cc::token_expect(c, lex::LexTokenRightParen, "')'");
        if (out) {
            if (!(AST_NODE(e)->flags & cc::AstNodeFlagLvalue) &&
                AST_NODE(e)->op == cc::AstNodeCast)
                cc::report_error(c, AST_NODE(e)->loc,
                                 "invalid use of a cast in an inline asm "
                                 "context requiring an lvalue");
            else if (!(AST_NODE(e)->flags & cc::AstNodeFlagLvalue))
                cc::report_error(c, AST_NODE(e)->loc,
                                 "invalid lvalue in asm output");
        } else {
            /* clang: an input only memory satisfies ("m", "o", "V") is an
               lvalue */
            /* (a cast or a statement expression is clang's warning under
               -fheinous-gnu-extensions, not this error) */
            if (cons && !(AST_NODE(e)->flags & cc::AstNodeFlagLvalue) &&
                AST_NODE(e)->op == cc::AstNodeCast && *c->strs[cons - 1].s &&
                !c->strs[cons - 1].s[strspn(c->strs[cons - 1].s, "moV%&,")])
                cc::report_error(c, AST_NODE(e)->loc,
                                 "invalid use of a cast in an inline asm "
                                 "context requiring an lvalue");
            else if (cons && !(AST_NODE(e)->flags & cc::AstNodeFlagLvalue) &&
                     AST_NODE(e)->op != cc::AstNodeCast &&
                     AST_NODE(e)->op != cc::AstNodeStatementExpression &&
                     *c->strs[cons - 1].s &&
                     !c->strs[cons - 1]
                          .s[strspn(c->strs[cons - 1].s, "moV%&,")])
                cc::report_error(c, AST_NODE(e)->loc,
                                 "invalid lvalue in asm input for constraint "
                                 "'%s'",
                                 c->strs[cons - 1].s);
            e = cc::conversion_decay(c, e);
        }
        cc::id_list_append(ops, name);
        cc::id_list_append(ops, cons);
        cc::id_list_append(ops, e);
        if (!cc::token_accept(c, lex::LexTokenComma))
            break;
    }
}

/* one ':' of an asm statement; "::" counts as two */
static int asm_colons_parse(cc::Context *c, int *pending)
{
    if (*pending) {
        (*pending)--;
        return 1;
    }
    if (cc::token_accept(c, lex::LexTokenColon))
        return 1;
    if (cc::token_accept(c, lex::LexTokenColonColon)) {
        *pending = 1;
        return 1;
    }
    return 0;
}

CC_PRIVATE uint32_t asm_statement_parse(cc::Context *c, bool toplevel)
{
    uint32_t loc = cc::tok(c)->loc, ai = c->nasm++, n = 0;
    AstAsmStatement *a = &c->asms[ai];

    if (cc::token_keyword(cc::tok(c)) ==
        cc::KW_asm) /* (clang -pedantic: the GNU spelling) */
        CC_REPORT_EXTENSION_MICROSOFT(c, "asm", "language-extension-token",
                                      cc::warning_group_pedantic, loc,
                                      "extension used");
    cc::IdList outs{}, ins{}, clob{}, labs{};
    int pending = 0;
    bool invalid = false;

    memset(a, 0, sizeof(*a));
    cc::next(c);
    for (;;) {
        int kw = cc::token_keyword(cc::tok(c));
        const char *qualifier = "";
        auto *seen = &a->vol;

        if (kw == cc::KW_volatile || kw == cc::KW___volatile__ ||
            kw == cc::KW___volatile)
            qualifier = "volatile", seen = &a->vol;
        else if (kw == cc::KW_inline || kw == cc::KW___inline__ ||
                 kw == cc::KW___inline)
            qualifier = "inline", seen = &a->inl;
        else if (kw == cc::KW_goto)
            qualifier = "goto", seen = &a->go;
        else
            break;
        /* clang: a qualifier is given once, and means nothing outside a function */
        if (*seen)
            cc::report_error(c, cc::tok(c)->loc, "duplicate asm qualifier '%s'",
                             qualifier);
        else if (toplevel)
            cc::report_error(c, cc::tok(c)->loc,
                             "meaningless '%s' on asm outside function",
                             qualifier);
        *seen = 1;
        cc::next(c);
    }
    cc::id_list_init(c, &outs), cc::id_list_init(c, &ins),
        cc::id_list_init(c, &clob), cc::id_list_init(c, &labs);
    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    a->tmpl = cc::asm_string_parse(c);
    if (!toplevel && cc::asm_colons_parse(c, &pending)) {
        a->extended = 1;
        if (!pending)
            cc::asm_operands_parse(c, &outs, nullptr, &invalid);
        if (cc::asm_colons_parse(c, &pending)) {
            if (!pending)
                cc::asm_operands_parse(c, &ins, &outs, &invalid);
            if (cc::asm_colons_parse(c, &pending)) {
                if (!pending && !cc::token_is(c, lex::LexTokenColon) &&
                    !cc::token_is(c, lex::LexTokenColonColon) &&
                    !cc::token_is(c, lex::LexTokenRightParen)) {
                    do {
                        uint32_t clobber_loc = cc::tok(c)->loc,
                                 clobber = cc::asm_string_parse(c);
                        const char *name = "";

                        if (clobber)
                            name = c->strs[clobber - 1].s;
                        if (clobber && strcmp(name, "memory") != 0 &&
                            strcmp(name, "cc") != 0 &&
                            strcmp(name, "unwind") != 0 &&
                            !cc::asm_register_name_is_known(c, name))
                            cc::report_error(
                                c, clobber_loc,
                                "unknown register name '%s' in asm", name);
                        cc::id_list_append(&clob, clobber);
                    } while (cc::token_accept(c, lex::LexTokenComma));
                }
                if (cc::asm_colons_parse(c, &pending)) {
                    if (!cc::token_is(c, lex::LexTokenRightParen)) {
                        do {
                            if (!cc::token_is(c, lex::LexTokenIdentifier))
                                cc::report_fatal(c, cc::tok(c)->loc,
                                                 "expected identifier");
                            cc::id_list_append(
                                &labs, cc::label_reference(c, cc::tok(c)->id,
                                                           cc::tok(c)->loc));
                            cc::next(c);
                        } while (cc::token_accept(c, lex::LexTokenComma));
                    }
                }
            }
        }
    }
    cc::token_expect(c, lex::LexTokenRightParen, "')'");
    a = &c->asms[ai];
    a->nout = outs.size() / 3;
    a->nin = ins.size() / 3;
    a->ops = static_cast<AstAsmOperand *>(
        cc::heap_allocate(c, (a->nout + a->nin + 1) * sizeof(AstAsmOperand)));
    for (uint32_t i = 0; i < a->nout; i++)
        a->ops[i] = VCC_LITERAL(AstAsmOperand, outs[3 * i], outs[3 * i + 1],
                                outs[3 * i + 2]);
    for (uint32_t i = 0; i < a->nin; i++)
        a->ops[a->nout + i] = VCC_LITERAL(AstAsmOperand, ins[3 * i],
                                          ins[3 * i + 1], ins[3 * i + 2]);
    /* clang: a symbolic operand name is used once in a statement */
    for (uint32_t i = 1; i < a->nout + a->nin; i++)
        for (uint32_t k = 0; k < i; k++)
            if (a->ops[i].name && a->ops[i].name == a->ops[k].name) {
                cc::report_error(
                    c, AST_NODE(a->ops[i].expr)->loc,
                    "duplicate use of asm operand name \"%.*s\"",
                    static_cast<int>(common::intern_ents[a->ops[i].name].len),
                    common::intern_ents[a->ops[i].name].s);
                break;
            }
    a->nclob = clob.size();
    a->clob = static_cast<uint32_t *>(
        cc::heap_allocate(c, (clob.size() + 1) * sizeof(uint32_t)));
    std::ranges::copy(clob, a->clob);
    a->nlabel = labs.size();
    a->labels = static_cast<uint32_t *>(
        cc::heap_allocate(c, (labs.size() + 1) * sizeof(uint32_t)));
    std::ranges::copy(labs, a->labels);
    cc::token_expect_semicolon(c, "after asm statement");
    n = cc::statement_new(c, cc::AstNodeAsm, loc, ai, 0, 0);
    return n;
}

CC_PRIVATE bool token_at_asm(cc::Context *c)
{
    int kw = cc::token_keyword(cc::tok(c));

    return kw == cc::KW_asm || kw == cc::KW___asm__ || kw == cc::KW___asm;
}

/* clang: an unknown identifier at the start of a statement that is a typo of a
   keyword ("retur x;", "stati int n;") is reported with the keyword and parsed as
   it (decls: a declaration may stand here).  Only before a token that cannot go on
   an expression, so a valid statement costs a lookup */
static bool statement_keyword_typo(cc::Context *c, bool decls)
{
    pp::Ptok *t = cc::tok(c);
    uint32_t kw = 0;
    int k = 0;

    if (t->kind != lex::LexTokenIdentifier || cc::token_keyword(t) ||
        cc::symbol_lookup(c, t->id)) /* declared: no peek */
        return false;
    k = cc::token_peek(c, 1)->kind;
    if (k != lex::LexTokenIdentifier && k != lex::LexTokenNumber &&
        k != lex::LexTokenCharacter && !cc::token_kind_is_string(k) &&
        k != lex::LexTokenLeftBrace && k != lex::LexTokenSemicolon &&
        k != lex::LexTokenStar)
        return false;
    t = cc::tok(c);
    if (!(kw = cc::typo_keyword_find(c, t->id, cc::CcTypoKeywordsStatement)))
        return false;
    if (!decls && (cc::keyword_class[cc::keyword_map[kw]] &
                   cc::CcKeywordClassStartsDeclaration))
        return false;
    cc::undeclared_report(c, "use of undeclared identifier", t->id, t->loc,
                          false, cc::CcTypoKeywordsStatement, &kw);
    cc::tok(c)->id = kw;
    return true;
}

/* "size_t n = 1;", "FILE *fp;" with the type's header missing: clang reports the
   undeclared identifier and then each declarator's uses; vcc parses a declaration of an
   invalid type, so the uses say nothing more.  Only where an expression cannot go on
   (a name after a name), or "AST_TYPE *p" with AST_TYPE a standard type (frontend/c/libnames.inc) */
static VCOLD VNOINLINE bool
statement_undeclared_type_declaration(cc::Context *c, cc::IdList *items)
{
    const pp::Ptok *t = cc::tok(c);
    int i = 1, k = 0;

    if (cc::symbol_lookup(c, t->id) || (t->flags & pp::PpTokenFlagFromMacro))
        return false;
    if (cc::token_peek(c, 1)->kind == lex::LexTokenStar) {
        if (!cc::library_header(c, t->id))
            return false;
        i = 2;
    }
    if (cc::token_peek(c, i)->kind != lex::LexTokenIdentifier ||
        cc::token_keyword(cc::token_peek(c, i)))
        return false;
    k = cc::token_peek(c, i + 1)->kind;
    if (k != lex::LexTokenEqual && k != lex::LexTokenSemicolon &&
        k != lex::LexTokenComma && k != lex::LexTokenLeftSquare)
        return false;
    c->undecl_ty = 1;
    cc::declaration_parse(c, items, false);
    c->undecl_ty = 0;
    return true;
}

/* the ';' after a part (e) of a for header; clang when it is missing: reported
   (unless e was invalid), then the rest of the part skipped up to a ';' or the ')' */
static void statement_for_semicolon_expect(cc::Context *c, uint32_t e)
{
    if (cc::token_accept(c, lex::LexTokenSemicolon)) [[likely]]
        return;
    if (!e || !AST_NODE_IS_ERROR(e))
        cc::token_expect_semicolon(c, "in 'for' statement specifier");
    cc::recovery_skip_close(c, -1);
    cc::token_accept(c, lex::LexTokenSemicolon);
}

/* one declaration or statement of a block (at loc), appended to items */
static void compound_statement_item_parse(cc::Context *c, uint32_t loc,
                                          cc::IdList *items, bool se,
                                          uint32_t *sedone)
{
    if (se &&
        items->size() >
            *sedone) { /* a statement expression: the one before was not the last */
        uint32_t ls = (*items)[items->size() - 1];

        while (AST_NODE(ls)->op == cc::AstNodeLabel)
            ls = AST_NODE(ls)->c;
        if (AST_NODE(ls)->op == cc::AstNodeExpression && AST_NODE(ls)->a)
            cc::unused_set_only_check(c, AST_NODE(ls)->a),
                cc::unused_value_check(c, AST_NODE(ls)->a, false);
        *sedone = items->size();
    }
    if (cc::token_is(c, lex::LexTokenEof)) {
        cc::report(c, "error", pp::main_file_end(c->p), nullptr, 0, nullptr, 0,
                   "expected '}'");
        cc::report_note(c, loc, "to match this '{'");
        longjmp(c->bail, 1);
    }
    if (cc::token_is_keyword(c, cc::KW___extension__) &&
        cc::token_is_declaration_start(c, cc::token_peek(c, 1)))
        cc::next(c);
    if (cc::token_is_keyword(c, cc::KW___attribute__) ||
        cc::token_is_keyword(c, cc::KW___attribute) ||
        cc::token_at_standard_attribute(c)) {
        Attrs a = {};

        cc::attribute_list_parse(c, &a);
        cc::musttail_attribute_note(c, &a);
        if (cc::token_accept(c, lex::LexTokenSemicolon))
            return; /* [[fallthrough]]; */
        if (cc::token_is_declaration_start(c, cc::tok(c))) {
            c->pend = a;
            c->has_pend = true;
            cc::declaration_parse(c, items, false);
            return;
        }
    }
    if (cc::token_is_declaration_start(c, cc::tok(c)) &&
        !(cc::token_is(c, lex::LexTokenIdentifier) &&
          cc::token_peek(c, 1)->kind == lex::LexTokenColon)) {
        cc::declaration_parse(c, items, false);
        return;
    }
    if (cc::token_is(c, lex::LexTokenIdentifier) &&
        !cc::token_keyword(cc::tok(c)) && cc::statement_keyword_typo(c, true) &&
        cc::token_is_declaration_start(c, cc::tok(c))) {
        cc::declaration_parse(c, items, false);
        return;
    }
    if (cc::token_is(c, lex::LexTokenIdentifier) &&
        !cc::token_keyword(cc::tok(c)) &&
        (cc::token_peek(c, 1)->kind == lex::LexTokenIdentifier ||
         cc::token_peek(c, 1)->kind == lex::LexTokenStar) &&
        cc::statement_undeclared_type_declaration(c, items))
        return;
    c->se_direct = se;
    uint32_t n = cc::statement_parse(c);

    if (AST_NODE(n)->op == cc::AstNodeBlock && AST_NODE(n)->aux == 1) {
        /* A flat label list is part of this block: in particular, its last
		 * labeled expression still supplies a statement expression's value. */
        for (uint32_t i = 0; i < AST_NODE(n)->c; i++)
            cc::id_list_append(items, c->lists[AST_NODE(n)->b + i]);
    } else {
        cc::id_list_append(items, n);
    }
}

CC_PRIVATE uint32_t compound_statement_parse(cc::Context *c,
                                             cc::AstQualifiedType *last)
{
    uint32_t loc = cc::tok(c)->loc, n = 0, sedone = 0;
    uint8_t fp_state = c->fp_state;
    cc::IdList items{}, locals{};

    cc::id_list_init(c, &items);
    cc::id_list_init(c, &locals);
    cc::token_expect(c, lex::LexTokenLeftBrace, "'{'");
    cc::scope_open(c);
    /* __label__ a, b; */
    while (cc::token_is_keyword(c, cc::KW___label__)) {
        cc::next(c);
        do {
            uint32_t l = 0;

            if (!cc::token_is(c, lex::LexTokenIdentifier))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            l = c->nlabel++;
            memset(&c->labels[l], 0, sizeof(Label));
            c->labels[l].name = cc::tok(c)->id;
            c->labels[l].loc = cc::tok(c)->loc;
            c->labels[l].local = 1;
            c->labels[l].shadow = cc::scope_get(c->ldir, cc::tok(c)->id);
            *cc::scope_slot(c, c->ldir, cc::tok(c)->id) = l;
            cc::id_list_append(&locals, l);
            cc::next(c);
        } while (cc::token_accept(c, lex::LexTokenComma));
        cc::token_expect_semicolon(c, "at end of declaration");
    }
    {
        cc::RecoveryPoint r{};

        if (CC_RECOVERY_ARM(c, &r))
            cc::recovery_restore(
                c, &r,
                cc::CcRecoveryBlock); /* after a parse error: on with the next statement */
        while (!cc::token_is(c, lex::LexTokenRightBrace)) {
            c->fp_state_throughout &= c->fp_state;
            cc::compound_statement_item_parse(
                c, loc, &items, last != nullptr,
                &sedone); /* (sedone: in memory across the longjmp) */
        }
        CC_RECOVERY_POP(c, &r);
    }
    /* (before the token behind the '}' and a #pragma STDC in front of that) */
    c->fp_state = fp_state, c->fp_state_block = c->fp_state_seen;
    /* (the code generator asks once per function: OFF may spread to the statements around its
       block, which are then not fused, but ON may not) */
    if (!(c->fp_state_throughout & cc::AstBodyFlagContraction))
        c->fp_state_block &= static_cast<uint8_t>(~cc::AstBodyFlagContraction);
    cc::next(c);
    if (last) {
        *last = cc::type_basic(cc::AstTypeVoid);
        uint32_t ls = 0;
        if (!items.empty()) {
            ls = items[items.size() - 1];
        } else {
            ls = 0;
        }

        while (
            ls &&
            AST_NODE(ls)->op ==
                cc::AstNodeLabel) /* clang: a labeled statement gives its value */
            ls = AST_NODE(ls)->c;
        if (ls && AST_NODE(ls)->op == cc::AstNodeExpression &&
            AST_NODE(ls)->a) {
            uint32_t e = cc::conversion_decay(c, AST_NODE(ls)->a);

            *last = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(e)->ty);
        }
    }
    for (uint32_t i = locals.size(); i-- > 0;) {
        Label *l = &c->labels[locals[i]];

        *cc::scope_slot(c, c->ldir, l->name) = l->shadow;
    }
    cc::scope_close(c);
    n = cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                          cc::id_list_freeze(c, &items), items.size());
    return n;
}

/* the body of an if, switch or loop: a block of its own (C99 6.8.4p3, 6.8.5p5) */
static uint32_t statement_sub_parse(cc::Context *c)
{
    uint32_t n = 0;

    if (c->o->std != 89)
        cc::scope_open(c);
    n = cc::statement_parse(c);
    if (c->o->std != 89)
        cc::scope_close(c);
    return n;
}

/* what follows a label, case or default: nothing before '}', a declaration (C23) or a statement */
static uint32_t labeled_statement_body_parse(cc::Context *c, uint32_t loc)
{
    if (cc::token_is(
            c,
            lex::
                LexTokenRightBrace)) /* label at end of compound statement (C23) */
        return cc::statement_new(c, cc::AstNodeExpression, loc, 0, 0, 0);
    uint32_t dl = cc::tok(c)->loc;
    bool pend = false;

    if (cc::token_is_keyword(c, cc::KW___attribute__) ||
        cc::token_is_keyword(c, cc::KW___attribute)) {
        Attrs a = {};

        cc::attribute_list_parse(c, &a);
        cc::musttail_attribute_note(c, &a);
        if (cc::token_accept(c, lex::LexTokenSemicolon))
            return cc::statement_new(c, cc::AstNodeExpression, loc, 0, 0,
                                     0); /* fallthrough; */
        if (!cc::token_is_declaration_start(c, cc::tok(c)))
            return cc::statement_parse(c);
        c->pend = a, c->has_pend = true, pend = true; /* VUNUSED int x; */
    }
    if (pend || (cc::token_is_declaration_start(c, cc::tok(c)) &&
                 !(cc::token_is(c, lex::LexTokenIdentifier) &&
                   cc::token_peek(c, 1)->kind == lex::LexTokenColon))) {
        cc::IdList items{};

        if (cc::keyword_map != cc::keyword_map_c23)
            cc::report_warning(
                c, "c23-extensions", true, nullptr, dl, nullptr, 0, nullptr, 0,
                "label followed by a declaration is a C23 extension");
        cc::id_list_init(c, &items);
        cc::declaration_parse(c, &items, false);
        /* Declaration packing does not introduce a lexical scope. */
        uint32_t n =
            cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                              cc::id_list_freeze(c, &items), items.size());

        AST_NODE(n)->aux = 1;
        return n;
    }
    return cc::statement_parse(c);
}

/* Flat label sequences are one block, not a chain of recursive statements.
 * This also bounds recursion in the semantic and machine-code AST walkers. */
static bool token_at_label(cc::Context *c)
{
    return cc::token_is_keyword(c, cc::KW_case) ||
           cc::token_is_keyword(c, cc::KW_default) ||
           (cc::token_is(c, lex::LexTokenIdentifier) &&
            !cc::token_keyword(cc::tok(c)) &&
            cc::token_peek(c, 1)->kind == lex::LexTokenColon);
}

/* Wide switches currently retain case bounds in signed Int128 storage.  The
 * source signedness must be checked before that storage loses it. */
static void statement_case_constant(cc::Context *c, I128 *value)
{
    uint32_t n = 0;
    if (cc::constant_expression_parse(c, value, &n) && c->switch_ty &&
        cc::type_is_bitint(c, c->switch_ty) &&
        !cc::type_is_signed(c, AST_NODE(n)->ty) && *value < 0)
        cc::report_error(c, AST_NODE(n)->loc,
                         "wide integer constant is not representable in this "
                         "128-bit constant-expression context");
}

static uint32_t labeled_statement_head_parse(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    uint32_t loc = t->loc;
    int kw = cc::token_keyword(t);

    switch (t->kind) {
    case lex::LexTokenIdentifier:
        if (!kw && cc::token_peek(c, 1)->kind == lex::LexTokenColon) {
            uint32_t l = cc::label_reference(c, t->id, loc), n = 0, s = 0;
            Attrs la = {};

            cc::next(c), cc::next(c);
            cc::attribute_list_parse(c, &la);
            if (c->labels[l].defined)
                cc::report_error(c, loc, "redefinition of label '%.*s'",
                                 CC_IDENTIFIER(c->labels[l].name));
            s = 0;
            n = cc::statement_new(c, cc::AstNodeLabel, loc, l, 0, s);
            c->labels[l].defined = n;
            return n;
        }
        break;
    default:
        break;
    }
    switch (kw) {
    case cc::KW_case: {
        I128 lo = 0, hi = 0;
        uint32_t s = 0, n = 0;

        uint32_t vloc = 0;

        cc::next(c);
        vloc = cc::tok(c)->loc;
        if (!c->in_switch)
            cc::report_error(c, loc,
                             "'case' statement not in switch statement");
        cc::statement_case_constant(c, &lo);
        hi = lo;
        if (cc::token_is(c, lex::LexTokenEllipsis)) {
            static constexpr const char *const g[] = {"pedantic", nullptr};

            if (!c->o->c2y)
                CC_REPORT_EXTENSION_MICROSOFT(
                    c, "...", "c2y-extensions", g, cc::tok(c)->loc,
                    "case ranges are a C2y extension");
            cc::next(c);
            cc::statement_case_constant(c, &hi);
        }
        cc::token_expect(c, lex::LexTokenColon, "':'");
        if (c->switch_ty)
            lo = cc::constant_truncate(c, lo, c->switch_ty),
            hi = cc::constant_truncate(c, hi, c->switch_ty);
        if (c->in_switch) {
            for (uint32_t i = c->case_base;
                 c->cases.size() - c->case_base < 64 && i < c->cases.size();
                 i++)
                if (lo <= c->cases[i].hi && c->cases[i].lo <= hi) {
                    char b[48];
                    I128 d = 0;
                    if (lo > c->cases[i].lo) {
                        d = lo;
                    } else {
                        d = c->cases[i].lo;
                    }

                    snprintf(b, sizeof(b), "%lld", static_cast<long long>(d));
                    cc::report(c, "error", vloc, nullptr, 0, nullptr, 0,
                               lo == hi && c->cases[i].lo == c->cases[i].hi
                                   ? "duplicate case value '%s'"
                                   : "duplicate case value '%s' in case range",
                               b);
                    cc::report_note(c, c->cases[i].loc,
                                    "previous case defined here");
                    break;
                }
            c->cases.push_back({.lo = lo, .hi = hi, .loc = vloc});
        }
        s = 0;
        c->ipool[c->nipool] = lo;
        c->ipool[c->nipool + 1] = hi;
        if (c->uv_any & 1)
            c->uv_any |= 8; /* (a jump from the switch: run the analysis) */
        n = cc::statement_new(c, cc::AstNodeCase, loc, c->nipool, c->nipool + 1,
                              s);
        c->nipool += 2;
        return n;
    }
    case cc::KW_default: {
        uint32_t s = 0;

        cc::next(c);
        cc::token_expect(c, lex::LexTokenColon, "':'");
        if (!c->in_switch)
            cc::report_error(c, loc,
                             "'default' statement not in switch statement");
        c->sw_default = true;
        s = 0;
        if (c->uv_any & 1)
            c->uv_any |= 8;
        return cc::statement_new(c, cc::AstNodeDefault, loc, 0, 0, s);
    }
    default:
        return 0;
    }
}

static uint32_t labeled_statement_parse(cc::Context *c, bool sed)
{
    cc::IdList labels{};
    uint32_t loc = cc::tok(c)->loc, last = 0, body = 0;
    bool named = true;

    cc::id_list_init(c, &labels);
    do {
        last = cc::labeled_statement_head_parse(c);
        named &= AST_NODE(last)->op == cc::AstNodeLabel;
        cc::id_list_append(&labels, last);
    } while (cc::token_at_label(c));
    c->se_direct = sed;
    body = cc::labeled_statement_body_parse(c, AST_NODE(last)->loc);
    if (AST_NODE(body)->op == cc::AstNodeBlock && AST_NODE(body)->aux == 1) {
        /* Keep labeled declarations in the enclosing block, including all
		 * declarators and their cleanup/stack lifetimes. */
        for (uint32_t i = 0; i < AST_NODE(body)->c; i++)
            cc::id_list_append(&labels, c->lists[AST_NODE(body)->b + i]);
    } else if (sed && named) {
        /* In a statement expression the value is the final expression,
		 * with its labels emitted immediately before it. */
        cc::id_list_append(&labels, body);
    } else {
        AST_NODE(last)->c = body;
    }
    if (labels.size() == 1)
        return last;
    uint32_t n =
        cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                          cc::id_list_freeze(c, &labels), labels.size());

    AST_NODE(n)->aux =
        1; /* synthetic label list, flattened by cc_compound_statement_item_parse */
    return n;
}

CC_PRIVATE uint32_t statement_parse(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    uint32_t loc = t->loc;
    int kw = cc::token_keyword(t);
    bool sed =
        c->se_direct; /* a statement of a statement expression's body: checked there (not the last) */

    c->se_direct = 0;
    if (port::
            stack_guard_low()) /* { { { ... and if/while bodies nest statements (cc_scope_open's limit may come later) */
        cc::report_fatal(c, loc, "statements nested too deeply");
    if (cc::token_at_label(c))
        return cc::labeled_statement_parse(c, sed);
    switch (t->kind) {
    case lex::LexTokenLeftBrace:
        return cc::compound_statement_parse(c, nullptr);
    case lex::LexTokenLeftSquare:
        if (cc::token_at_standard_attribute(
                c)) { /* [[fallthrough]]; and friends: no effect on the statement */
            Attrs a = {};

            cc::attribute_list_parse(c, &a);
            cc::musttail_attribute_note(c, &a);
            return cc::statement_parse(c);
        }
        break;
    case lex::LexTokenSemicolon:
        cc::next(c);
        return cc::statement_new(c, cc::AstNodeExpression, loc, 0, 0, 0);
    default:
        break;
    }
    switch (kw) {
    case cc::KW_if: {
        uint32_t cnd = 0, th = 0, el = 0;

        cc::next(c);
        if (c->o->std != 89)
            cc::scope_open(
                c); /* C99 6.8.4p3: a selection statement is a block, and so is each substatement */
        cnd = cc::statement_condition_parse(c, "if");
        {
            /* clang: runtime-behaviour warnings only in reachable code */
            cc::Value cv{};
            int k = 0;
            if (cc::eval(c, cnd, &cv) && cv.kind == cc::CcValueInteger) {
                k = static_cast<int>(cv.i != 0);
            } else {
                k = -1;
            }
            uint32_t rp = c->prevloc, tb = cc::tok(c)->loc, eb = 0, n = 0;

            c->cnd++;
            c->dead += k == 0;
            th = cc::statement_sub_parse(c);
            c->dead -= k == 0;
            cc::node_span_set(c, th,
                              tb); /* (for -Wsometimes-uninitialized's notes) */
            if (cc::token_is_keyword(c, cc::KW_else)) {
                cc::next(c);
                eb = cc::tok(c)->loc;
                c->dead += k == 1;
                el = cc::statement_sub_parse(c);
                c->dead -= k == 1;
                cc::node_span_set(c, el, eb);
            }
            c->cnd--;
            if (c->o->std != 89)
                cc::scope_close(c);
            n = cc::statement_new(c, cc::AstNodeIf, loc, cnd, th, el);
            c->span[n] = VCC_LITERAL(diag::Span, loc, rp);
            return n;
        }
    }
    case cc::KW_while: {
        uint32_t cnd = 0, body = 0;

        cc::next(c);
        if (c->o->std != 89)
            cc::scope_open(c);
        cnd = cc::statement_condition_parse(c, "while");
        c->in_loop++;
        c->cnd++, body = cc::statement_sub_parse(c), c->cnd--;
        c->in_loop--;
        if (c->o->std != 89)
            cc::scope_close(c);
        return cc::statement_new(c, cc::AstNodeWhile, loc, cnd, body, 0);
    }
    case cc::KW_do: {
        uint32_t cnd = 0, body = 0;

        cc::next(c);
        if (c->o->std != 89)
            cc::scope_open(c);
        c->in_loop++;
        c->cnd++, body = cc::statement_sub_parse(c), c->cnd--;
        c->in_loop--;
        if (!cc::token_is_keyword(c, cc::KW_while))
            cc::report_fatal(c, cc::tok(c)->loc,
                             "expected 'while' in do/while loop");
        cc::next(c);
        cnd = cc::statement_condition_parse(c, "while");
        if (c->o->std != 89)
            cc::scope_close(c);
        cc::token_expect_semicolon(c, "after do/while statement");
        return cc::statement_new(c, cc::AstNodeDo, loc, cnd, body, 0);
    }
    case cc::KW_for: {
        uint32_t init = 0, cnd = 0, step = 0, body = 0, n = 0;
        cc::IdList sb{};
        cc::RecoveryPoint r{};
        uint32_t open = 0;

        cc::next(c);
        open = cc::tok(c)->loc;
        if (!cc::token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
            cc::token_expect_left_paren_fail(c, "for");
        cc::next(c);
        if (c->o->std != 89)
            cc::scope_open(c);
        if (CC_RECOVERY_ARM(
                c, &r)) { /* an error in the header: on with the body */
            cc::recovery_restore(c, &r, cc::CcRecoveryForHead);
            init = cnd = step = 0;
            goto for_body;
        }
        c->for_head = true;
        if (cc::token_is_declaration_start(c, cc::tok(c))) {
            cc::IdList items{};

            cc::id_list_init(c, &items);
            cc::declaration_parse(c, &items, false);
            init =
                cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                                  cc::id_list_freeze(c, &items), items.size());
        } else {
            uint32_t e = 0;

            if (!cc::token_is(c, lex::LexTokenSemicolon))
                init = cc::statement_new(c, cc::AstNodeExpression, loc,
                                         e = cc::expr(c), 0, 0);
            cc::statement_for_semicolon_expect(c, e);
        }
        if (!cc::token_is(c, lex::LexTokenSemicolon)) {
            cnd = cc::conversion_decay(c, cc::expr(c));
            cc::statement_assignment_condition_warn(c, cnd);
            cnd = cc::condition_scalar(c, cnd, "for");
        }
        cc::statement_for_semicolon_expect(c, cnd);
        c->for_head = false;
        if (!cc::token_is(c, lex::LexTokenRightParen))
            step = cc::expr(c);
        cc::token_expect_close(c, lex::LexTokenRightParen, open, step);
    for_body:
        CC_RECOVERY_POP(c, &r);
        c->in_loop++;
        c->cnd++, body = cc::statement_sub_parse(c), c->cnd--;
        c->in_loop--;
        if (init && AST_NODE(init)->op == cc::AstNodeExpression &&
            AST_NODE(init)
                ->a) /* clang's ActOnForStmt: the first and third clauses */
            cc::unused_set_only_check(c, AST_NODE(init)->a),
                cc::unused_value_check(c, AST_NODE(init)->a, false);
        if (step)
            cc::unused_set_only_check(c, step);
        if (c->o->std != 89)
            cc::scope_close(c);
        cc::id_list_init(c, &sb);
        cc::id_list_append(&sb, step);
        cc::id_list_append(&sb, body);
        n = cc::statement_new(c, cc::AstNodeFor, loc, init, cnd,
                              cc::id_list_freeze(c, &sb));
        return n;
    }
    case cc::KW_switch: {
        uint32_t cnd = 0, body = 0, open = 0;
        cc::AstQualifiedType et = 0;
        cc::AstQualifiedType saved = c->switch_ty;

        cc::next(c);
        if (c->o->std != 89)
            cc::scope_open(c);
        open = cc::tok(c)->loc;
        if (!cc::token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
            cc::token_expect_left_paren_fail(c, "switch");
        cc::next(c);
        cnd = cc::expr(c);
        et = AST_NODE(cnd)->ty;
        while (AST_NODE(cnd)->op == cc::AstNodeCast && AST_NODE(cnd)->a &&
               !c->span[cnd].e &&
               AST_TYPE_KIND(c, AST_NODE(AST_NODE(cnd)->a)->ty) ==
                   cc::AstTypeEnum)
            cnd = AST_NODE(cnd)->a,
            et = AST_NODE(cnd)
                     ->ty; /* -Wswitch looks at the enum before promotion */
        cnd = cc::node_rvalue(c, cnd);
        cc::token_expect_close(c, lex::LexTokenRightParen, open, cnd);
        if (!cc::type_is_integer(c, AST_NODE(cnd)->ty)) {
            diag::Span r = cc::node_range(c, cnd);

            cc::report(
                c, "error", loc, &r, 1, nullptr, 0,
                "statement requires expression of integer type ('%s' invalid)",
                cc::tyname(c, AST_NODE(cnd)->ty));
        }
        c->switch_ty = AST_NODE(cnd)->ty;
        c->in_switch++;
        {
            uint32_t sb = c->case_base;
            bool sd = c->sw_default;

            c->case_base = c->cases.size();
            c->sw_default = false;
            c->cnd++, body = cc::statement_sub_parse(c), c->cnd--;
            if (!c->sw_default && AST_TYPE_KIND(c, et) == cc::AstTypeEnum)
                cc::statement_switch_enum_warn(c, et, cnd);
            if (!c->sw_default) {
                cc::Value cv{};

                if (cc::eval(c, cnd, &cv) && cv.kind == cc::CcValueInteger) {
                    bool hit = false;

                    for (uint32_t i = c->case_base; i < c->cases.size() && !hit;
                         i++)
                        hit = cv.i >= c->cases[i].lo && cv.i <= c->cases[i].hi;
                    if (!hit) {
                        diag::Span r = cc::node_range(c, cnd);

                        if (cc::type_is_signed(c, AST_NODE(cnd)->ty))
                            cc::report(c, "warning", r.b, nullptr, 0, nullptr,
                                       0,
                                       "no case matching constant switch "
                                       "condition '%lld'",
                                       static_cast<long long>(cv.i));
                        else
                            cc::report(c, "warning", r.b, nullptr, 0, nullptr,
                                       0,
                                       "no case matching constant switch "
                                       "condition '%llu'",
                                       static_cast<unsigned long long>(cv.i));
                    }
                }
            }
            cc::statement_switch_duplicates_check(c);
            c->cases.resize(c->case_base), c->case_base = sb;
            c->sw_default = sd;
        }
        c->in_switch--;
        c->switch_ty = saved;
        if (c->o->std != 89)
            cc::scope_close(c);
        return cc::statement_new(c, cc::AstNodeSwitch, loc, cnd, body, 0);
    }
    case cc::KW_break:
        cc::next(c);
        if (!c->in_loop && !c->in_switch)
            cc::report_error(
                c, loc, "'break' statement not in loop or switch statement");
        cc::token_expect_semicolon(c, "after break statement");
        return cc::statement_new(c, cc::AstNodeBreak, loc, 0, 0, 0);
    case cc::KW_continue:
        cc::next(c);
        if (!c->in_loop)
            cc::report_error(c, loc,
                             "'continue' statement not in loop statement");
        cc::token_expect_semicolon(c, "after continue statement");
        return cc::statement_new(c, cc::AstNodeContinue, loc, 0, 0, 0);
    case cc::KW_return: {
        static constexpr const char *const return_group[] = {"return-type",
                                                             nullptr};
        uint32_t e = 0;
        cc::AstQualifiedType rt = 0;
        if (c->fn) {
            rt = AST_TYPE(c, c->syms[c->fn].ty)->base;
        } else {
            rt = cc::type_basic(cc::AstTypeInt);
        }

        uint32_t musttail = c->musttail_loc;

        c->musttail_loc = 0;
        cc::next(c);
        if (musttail && cc::token_is(c, lex::LexTokenSemicolon))
            cc::musttail_return_check(c, 0, loc, musttail);
        if (!cc::token_is(c, lex::LexTokenSemicolon)) {
            c->in_musttail = musttail != 0;
            uint32_t operand = cc::expr(c);

            c->in_musttail = false;
            if (musttail)
                cc::musttail_return_check(c, operand, loc, musttail);
            e = cc::conversion_decay(c, operand);
            if (!cc::type_is_void(c, rt) &&
                !cc::type_is_void(c, AST_NODE(e)->ty)) {
                if (!(cc::type_is_record(c, rt) &&
                      !cc::type_is_complex(c, rt))) {
                    e = cc::conversion_apply_as(
                        c, e, rt, cc::CcConversionContextReturn, loc);
                }
            } else if (!cc::type_is_void(c, rt) &&
                       cc::type_is_void(c, AST_NODE(e)->ty) &&
                       !(AST_NODE(e)->flags & cc::AstNodeFlagError)) {
                diag::Span r = cc::node_range(c, e);
                std::array<char, 256> f{};

                snprintf(
                    f.data(), sizeof f, "%s",
                    cc::tyname(c, AST_NODE(e)->ty)); /* tyname: one buffer */
                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "returning '%s' from a function with incompatible "
                           "result type '%s'",
                           f.data(), cc::tyname(c, rt));
            } else if (cc::type_is_void(c, rt) &&
                       !cc::type_is_void(c, AST_NODE(e)->ty) && c->fn &&
                       !(AST_NODE(e)->flags & cc::AstNodeFlagError)) {
                diag::Span r = cc::node_range(c, e);

                cc::report_flag_error(
                    c, "return-mismatch", return_group, loc, &r, 1,
                    "void function '%.*s' should not return a value",
                    CC_IDENTIFIER(c->syms[c->fn].name));
            } else if (cc::type_is_void(c, rt) && c->fn) /* (clang -pedantic) */
                CC_REPORT_EXTENSION(
                    c, "pedantic", NULL, loc,
                    "void function '%.*s' should not return void expression",
                    CC_IDENTIFIER(c->syms[c->fn].name));
        } else if (c->fn && !cc::type_is_void(c, rt) && !c->o->implicit_int) {
            cc::report_flag_error(
                c, "return-mismatch", return_group, loc, nullptr, 0,
                "non-void function '%.*s' should return a value",
                CC_IDENTIFIER(c->syms[c->fn].name));
        }
        if ((e && AST_NODE_IS_ERROR(e)) &&
            !cc::token_is(c, lex::LexTokenSemicolon)) [[unlikely]]
            cc::recovery_skip_semicolon(
                c); /* clang: after an invalid expression, silently */
        else
            cc::token_expect_semicolon(c, "after return statement");
        if (e && c->fn && !AST_NODE_IS_ERROR(e))
            cc::return_stack_address_check(c, e, false);
        if (c->fn && (c->syms[c->fn].flags & cc::AstSymbolFlagNoreturn))
            cc::report_warning(
                c, "invalid-noreturn", true, nullptr, loc, nullptr, 0, nullptr,
                0, "function '%.*s' declared 'noreturn' should not return",
                CC_IDENTIFIER(c->syms[c->fn].name));
        return cc::statement_new(c, cc::AstNodeReturn, loc, e, 0, 0);
    }
    case cc::KW_goto:
        cc::next(c);
        if (cc::token_is(c, lex::LexTokenStar)) {
            uint32_t e = 0;

            CC_REPORT_EXTENSION_MICROSOFT(
                c, "*", "gnu-label-as-value", cc::warning_group_gnu,
                cc::tok(c)->loc, "use of GNU indirect-goto extension");
            cc::next(c);
            e = cc::conversion_decay(c, cc::expr(c));

            cc::token_expect_semicolon(c, "after goto statement");
            return cc::statement_new(c, cc::AstNodeGotoIndirect, loc, e, 0, 0);
        }
        if (!cc::token_is(c, lex::LexTokenIdentifier))
            cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
        {
            uint32_t l =
                cc::label_reference(c, cc::tok(c)->id, cc::tok(c)->loc);

            cc::next(c);
            cc::token_expect_semicolon(c, "after goto statement");
            if (c->uv_any & 1)
                c->uv_any |=
                    8; /* (a jump past a later assignment: run the analysis) */
            return cc::statement_new(c, cc::AstNodeGoto, loc, l, 0, 0);
        }
    case cc::KW_asm:
    case cc::KW___asm__:
    case cc::KW___asm:
        return cc::asm_statement_parse(c, false);
    case cc::KW___attribute__:
    case cc::KW___attribute: {
        Attrs a = {};

        cc::attribute_list_parse(c, &a);
        if (cc::token_accept(c, lex::LexTokenSemicolon))
            return cc::statement_new(c, cc::AstNodeExpression, loc, 0, 0,
                                     0); /* fallthrough etc. */
        return cc::statement_parse(c);
    }
    default:
        break;
    }
    if (cc::statement_keyword_typo(c, false))
        return cc::statement_parse(c);
    if (cc::token_is(c, lex::LexTokenIdentifier) &&
        !cc::token_keyword(cc::tok(c)) &&
        cc::token_peek(c, 1)->kind == lex::LexTokenIdentifier &&
        !cc::token_keyword(cc::token_peek(c, 1)) &&
        !cc::symbol_lookup(c, cc::tok(c)->id)) {
        /* "foo_t x;" with foo_t unknown: clang reports the identifier and skips the statement */
        cc::undeclared_report(c, "use of undeclared identifier", cc::tok(c)->id,
                              cc::tok(c)->loc, false, 0, nullptr);
        while (!cc::token_is(c, lex::LexTokenSemicolon) &&
               !cc::token_is(c, lex::LexTokenRightBrace) &&
               !cc::token_is(c, lex::LexTokenEof))
            cc::next(c);
        cc::token_accept(c, lex::LexTokenSemicolon);
        return cc::statement_new(c, cc::AstNodeExpression, loc, 0, 0, 0);
    }
    {
        int er = c->errors;
        uint32_t e = cc::expr(c);

        if (!AST_NODE_IS_ERROR(e) && c->errors == er)
            [[likely]] { /* (an invalid expression: reported already) */
            bool cmp = !c->in_stmtexpr && cc::unused_comparison_check(c, e);

            if (!c->in_stmtexpr)
                cc::unused_result_check(c, e, true);
            if (!sed)
                cc::unused_set_only_check(c, e);
            if (!sed && !cmp &&
                !(c->in_stmtexpr && AST_NODE(e)->op == cc::AstNodeBinary &&
                  lex::token_is_comparison(AST_NODE(e)->aux) &&
                  !(AST_NODE(e)->flags &
                    (cc::AstNodeFlagParenthesized | cc::AstNodeFlagFromMacro))))
                cc::unused_value_check(c, e, false);
        }
        if (!cc::token_is(c, lex::LexTokenSemicolon) && AST_NODE_IS_ERROR(e))
            [[unlikely]]
            cc::recovery_skip_semicolon(
                c); /* clang: after an invalid expression, silently to the ';' */
        else
            cc::token_expect_semicolon(c, "after expression");
        return cc::statement_new(c, cc::AstNodeExpression, loc, e, 0, 0);
    }
}

} // namespace cc
