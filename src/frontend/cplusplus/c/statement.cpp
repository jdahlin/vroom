/* vcc front end: statements (asm statements and switch checks included) */
module;

#include "port/jump.h"
#include <algorithm>
#include <array>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- statements ---------------- */

uint32_t label_reference(Context *c, uint32_t name, uint32_t loc)
{
    uint32_t l = scope_get(c->ldir, name);

    if (l)
        return l;
    l = c->nlabel++;
    memset(&c->labels[l], 0, sizeof(Label));
    c->labels[l].name = name;
    c->labels[l].loc = loc;
    c->labels[l].shadow = 0;
    *scope_slot(c, c->ldir, name) = l;
    return l;
}

uint32_t statement_new(Context *c, int op, uint32_t loc, uint32_t a, uint32_t b,
                       uint32_t cc_)
{
    uint32_t n = node_new(c, op, type_basic(AstTypeVoid), loc);

    node_at(c, n)->a = a, node_at(c, n)->b = b, node_at(c, n)->c = cc_;
    return n;
}

/* -Wparentheses: "if (x = 1)" */
static void statement_assignment_condition_warn(Context *c, uint32_t e)
{
    if (node_at(c, e)->op == AstNodeAssign && !node_at(c, e)->aux &&
        !(node_at(c, e)->flags & (AstNodeFlagParenthesized |
                                  AstNodeFlagFromMacro | AstNodeFlagError))) {
        uint32_t op = node_at(c, e)->loc;
        diag::Span r[2] = {node_range(c, node_at(c, e)->a),
                           node_range(c, node_at(c, e)->b)};
        diag::Span all = {.b = r[0].b, .e = r[1].e};
        diag::Fixit p2[2] = {
            {.b = all.b, .e = all.b, .s = "(", .app = diag::ApplicabilityMaybe},
            {.b = all.e,
             .e = all.e,
             .s = ")",
             .app = diag::ApplicabilityMaybe}};
        diag::Fixit eq = {
            .b = op, .e = op + 1, .s = "==", .app = diag::ApplicabilityMaybe};

        if (report_warning(c, "parentheses", true, warning_group_all, op, &all,
                           1, nullptr, 0,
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
    SwitchCase v;
    uint32_t index;
};

/* whether a sorts before b: by low value, then source order */
static bool statement_case_before(const SwitchCaseOrder &a,
                                  const SwitchCaseOrder &b)
{
    if (a.v.lo != b.v.lo)
        return a.v.lo < b.v.lo;
    return a.index < b.index;
}

static void statement_switch_duplicates_check(Context *c)
{
    uint32_t n = c->cases.size() - c->case_base, count = 0;
    SwitchCaseOrder *a = nullptr, *high = nullptr;

    if (n <= 64)
        return;
    a = static_cast<SwitchCaseOrder *>(heap_allocate(c, n * sizeof(*a)));
    for (uint32_t i = 0; i < n; i++) {
        SwitchCase v = c->cases[c->case_base + i];

        if (v.lo <= v.hi)
            a[count++] = VCC_LITERAL(SwitchCaseOrder, v, i);
    }
    std::sort(a, a + count, statement_case_before);
    if (!count)
        return;
    high = &a[0];
    for (uint32_t i = 1; i < count; i++) {
        SwitchCaseOrder *cur = &a[i];

        if (cur->v.lo <= high->v.hi) {
            SwitchCaseOrder *later = nullptr;
            if (cur->index > high->index) {
                later = cur;
            } else {
                later = high;
            }
            SwitchCaseOrder *prior = nullptr;
            if (later == cur) {
                prior = high;
            } else {
                prior = cur;
            }

            if (later->index >= 64) {
                char b[48];

                snprintf(b, sizeof b, "%lld",
                         static_cast<long long>(cur->v.lo));
                report(c, "error", later->v.loc, nullptr, 0, nullptr, 0,
                       later->v.lo == later->v.hi && prior->v.lo == prior->v.hi
                           ? "duplicate case value '%s'"
                           : "duplicate case value '%s' in case range",
                       b);
                report_note(c, prior->v.loc, "previous case defined here");
            }
        }
        if (cur->v.hi > high->v.hi)
            high = cur;
    }
}

/* -Wswitch: "enumeration value 'CC_COMPLEX_BINARY' not handled in switch" (no default label) */
static void statement_switch_enum_warn(Context *c, AstQualifiedType et,
                                       uint32_t cnd)
{
    const Tag *t = &c->types.tags[type_at(c, et)->aux];
    std::array<uint32_t, 3> miss{};
    uint32_t nmiss = 0;
    char b[512];
    size_t k = 0;

    for (uint32_t i = 0; i < t->nenum; i++) {
        const Sym *y = &c->syms[c->lists[t->enums + i]];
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

        k += static_cast<size_t>(
            snprintf(b + k, sizeof(b) - k, "%s'%.*s'", sep,
                     identifier_length(c->syms[miss[i]].name),
                     identifier_string(c->syms[miss[i]].name)));
        if (k >= sizeof(b))
            return;
    }
    if (nmiss > 3)
        snprintf(b + k, sizeof(b) - k, ", and %u more", nmiss - 3);
    {
        diag::Span r = node_range(c, cnd);

        const char *selected = nullptr;
        if (nmiss > 1) {
            selected = "s";
        } else {
            selected = "";
        }
        report_warning(
            c, "switch", true, warning_group_all, r.b, nullptr, 0, nullptr, 0,
            "enumeration value%s %s not handled in switch", selected, b);
    }
}

static uint32_t statement_condition_parse(Context *c, const char *kw)
{
    uint32_t e = 0, open = tok(c)->loc;

    if (!token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
        token_expect_left_paren_fail(c, kw);
    next(c);
    e = conversion_decay(c, expr(c));
    statement_assignment_condition_warn(c, e);
    token_expect_close(c, lex::LexTokenRightParen, open, e);
    return condition_scalar(c, e, "statement");
}

static uint32_t asm_string_parse(Context *c)
{
    return attribute_string_parse(c, 0);
}

/* a constraint or a clobber (what): no character of it is null */
static uint32_t asm_word_parse(Context *c, const char *what, bool *invalid)
{
    const uint32_t loc = tok(c)->loc;
    const uint32_t word = asm_string_parse(c);
    if (word && strlen(c->strs[word - 1].s) + 1 != c->strs[word - 1].n) {
        report_error(c, loc, "%s contains an embedded null character", what);
        *invalid = true;
    }
    return word;
}

/* the register string `word` names, spelled as the target does: a number is
   an index in GCC's list, and a "%" may precede a name */
uint32_t asm_register_word(Context *c, uint32_t word)
{
    const char *spelled = c->strs[word - 1].s;
    std::array<char, 8> numbered = {0};
    const char *name = frontend::assembly_register_spelling(target_is_x86_64(c),
                                                            spelled, numbered);
    if (name == spelled)
        return word;
    size_t length = strlen(name);
    char *kept = static_cast<char *>(heap_allocate(c, length + 16));
    memset(kept, 0, length + 16);
    memcpy(kept, name, length);
    c->strs[c->nstr++] = VCC_LITERAL(
        Cstr, kept, static_cast<uint32_t>(length) + 1, 1, lex::LexTokenString);
    return c->nstr;
}

bool asm_register_name_is_known(Context *c, const char *s)
{
    return frontend::assembly_register_is_known(target_is_x86_64(c), s);
}

/* whether operand constraint s of an input names an output: a number or
   "[name]" of one that is not read too ("+"); one that names none is taken */
static bool asm_matching_is_valid(Context *c, const char *s, const IdList &outs)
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
                const port::Vident *name = &port::intern_ents[outs[k]];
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

/* whether an object of type t is const, or has a const member */
static bool asm_type_is_read_only(Context *c, AstQualifiedType t)
{
    AstQualifiedType element = t;
    while (type_is_array(c, element))
        element = type_at(c, element)->base;
    if (ast_type_qualifiers(element) & AstQualifierConst)
        return true;
    /* (clang looks into a member that is a class, not an array of them) */
    if (!type_is_record(c, t) || !type_complete(c, t))
        return false;
    const Tag *record = &c->types.tags[type_at(c, t)->aux];
    for (uint32_t i = 0; i < record->nfield; i++)
        if (asm_type_is_read_only(c, record->f[i].ty))
            return true;
    return false;
}

/* operand e, an lvalue, under constraint cons: clang's checks of what it
   designates; false when one was reported */
static bool asm_lvalue_check(Context *c, uint32_t e, const char *cons, bool out)
{
    const AstQualifiedType type = node_at(c, e)->ty;
    const uint32_t loc = node_at(c, e)->loc;

    if (node_at(c, e)->op == AstNodeDereference && !type_complete(c, type) &&
        !type_is_array(c, type) && (out || !type_is_void(c, type))) {
        report_error(c, loc,
                     "dereference of pointer to incomplete type "
                     "'%s'",
                     tyname(c, type));
        return false;
    }
    if (out && asm_type_is_read_only(c, type)) {
        report_error(c, loc, "invalid lvalue in asm output");
        return false;
    }
    if (node_bitfield(c, e) && strpbrk(cons, "mogVQX")) {
        const char *side = "input";
        if (out)
            side = "output";
        report_error(c, loc,
                     "reference to a bit-field in asm %s with a memory "
                     "constraint '%s'",
                     side, cons);
        return false;
    }
    return true;
}

/* input e, under a constraint only an immediate satisfies: a constant is of
   the constraint's range (that it is one, the lowering says: it may be after
   inlining) */
static void asm_immediate_check(Context *c, uint32_t e, const char *cons)
{
    const frontend::AssemblyImmediate wanted =
        frontend::assembly_immediate(target_is_x86_64(c), cons);
    Value value = {};

    if (!wanted.required || (node_at(c, e)->flags & AstNodeFlagError))
        return;
    if (eval(c, e, &value) && value.kind == CcValueInteger &&
        !type_is_float(c, node_at(c, e)->ty) &&
        !wanted.admits(value.i, static_cast<uint32_t>(
                                    type_size(c, node_at(c, e)->ty) * 8)))
        report_error(c, node_at(c, e)->loc,
                     "value '%lld' out of range for constraint '%s'",
                     static_cast<long long>(value.i), cons);
}

/* outs: the outputs before an input's list, null for the outputs' own */
static void asm_operands_parse(Context *c, IdList *ops, const IdList *outs,
                               bool *invalid)
{
    if (token_is(c, lex::LexTokenColon) ||
        token_is(c, lex::LexTokenColonColon) ||
        token_is(c, lex::LexTokenRightParen))
        return;
    const bool out = !outs;
    for (;;) {
        uint32_t name = 0, cons = 0, e = 0;

        if (token_accept(c, lex::LexTokenLeftSquare)) {
            if (token_is(c, lex::LexTokenIdentifier))
                name = tok(c)->id;
            next(c);
            token_expect(c, lex::LexTokenRightSquare, "']'");
        }
        uint32_t cons_loc = tok(c)->loc;

        const char *what = "input constraint";
        if (out)
            what = "output constraint";
        cons = asm_word_parse(c, what, invalid);
        if (cons && !*invalid &&
            (!frontend::assembly_constraint_is_valid(
                 target_is_x86_64(c), c->strs[cons - 1].s, out) ||
             (outs && !asm_matching_is_valid(c, c->strs[cons - 1].s, *outs)))) {
            *invalid = true; /* (clang: one per statement) */
            if (out)
                report_error(c, cons_loc,
                             "invalid output constraint '%s' in asm",
                             c->strs[cons - 1].s);
            else
                report_error(c, cons_loc,
                             "invalid input constraint '%s' in asm",
                             c->strs[cons - 1].s);
        }
        token_expect(c, lex::LexTokenLeftParen, "'('");
        e = expr(c);
        token_expect(c, lex::LexTokenRightParen, "')'");
        if (out) {
            if (!(node_at(c, e)->flags & AstNodeFlagLvalue) &&
                node_at(c, e)->op == AstNodeCast)
                report_error(c, node_at(c, e)->loc,
                             "invalid use of a cast in an inline asm "
                             "context requiring an lvalue");
            else if (!(node_at(c, e)->flags & AstNodeFlagLvalue))
                report_error(c, node_at(c, e)->loc,
                             "invalid lvalue in asm output");
            else if (cons)
                asm_lvalue_check(c, e, c->strs[cons - 1].s, true);
        } else {
            /* clang: an input only memory satisfies ("m", "o", "V") is an
               lvalue */
            /* (a cast is clang's warning under -fheinous-gnu-extensions) */
            if (cons && !(node_at(c, e)->flags & AstNodeFlagLvalue) &&
                node_at(c, e)->op == AstNodeCast && *c->strs[cons - 1].s &&
                !c->strs[cons - 1].s[strspn(c->strs[cons - 1].s, "moV%&,*?!")])
                report_error(c, node_at(c, e)->loc,
                             "invalid use of a cast in an inline asm "
                             "context requiring an lvalue");
            else if (cons && !(node_at(c, e)->flags & AstNodeFlagLvalue) &&
                     node_at(c, e)->op != AstNodeCast && *c->strs[cons - 1].s &&
                     !c->strs[cons - 1]
                          .s[strspn(c->strs[cons - 1].s, "moV%&,*?!")])
                report_error(c, node_at(c, e)->loc,
                             "invalid lvalue in asm input for constraint "
                             "'%s'",
                             c->strs[cons - 1].s);
            else if (cons && type_is_void(c, node_at(c, e)->ty) &&
                     !(node_at(c, e)->flags & AstNodeFlagError))
                report_error(c, node_at(c, e)->loc,
                             "invalid type '%s' in asm input for "
                             "constraint '%s'",
                             tyname(c, node_at(c, e)->ty), c->strs[cons - 1].s);
            else if (cons &&
                     (!(node_at(c, e)->flags & AstNodeFlagLvalue) ||
                      asm_lvalue_check(c, e, c->strs[cons - 1].s, false)))
                asm_immediate_check(c, e, c->strs[cons - 1].s);
            e = conversion_decay(c, e);
        }
        id_list_append(ops, name);
        id_list_append(ops, cons);
        id_list_append(ops, e);
        if (!token_accept(c, lex::LexTokenComma))
            break;
    }
}

/* one ':' of an asm statement; "::" counts as two */
static int asm_colons_parse(Context *c, int *pending)
{
    if (*pending) {
        (*pending)--;
        return 1;
    }
    if (token_accept(c, lex::LexTokenColon))
        return 1;
    if (token_accept(c, lex::LexTokenColonColon)) {
        *pending = 1;
        return 1;
    }
    return 0;
}

/* the labels of an asm goto, one at least */
static void asm_labels_parse(Context *c, IdList *labels, IdList *locs)
{
    do {
        if (!token_is(c, lex::LexTokenIdentifier) || token_keyword(tok(c))) {
            report_error(c, tok(c)->loc, "expected identifier");
            recovery_skip_close(c, -1);
            return;
        }
        id_list_append(locs, tok(c)->loc);
        id_list_append(labels, label_reference(c, tok(c)->id, tok(c)->loc));
        next(c);
    } while (token_accept(c, lex::LexTokenComma));
}

/* the output input i of statement a is tied to, by number or by name, -1
   none */
static int asm_tied_output(Context *c, const AstAsmStatement *a, uint32_t i)
{
    if (!a->ops[i].constraint)
        return -1;
    const char *cons = c->strs[a->ops[i].constraint - 1].s;
    if (strpbrk(cons, "#Y"))
        return -1; /* (a comment's or a name's digits) */
    cons += strcspn(cons, "[0123456789");
    if (*cons == '[') {
        const size_t length = strcspn(++cons, "]");
        for (uint32_t k = 0; k < a->nout; k++) {
            const port::Vident *name = &port::intern_ents[a->ops[k].name];
            if (a->ops[k].name && name->len == length &&
                !memcmp(name->s, cons, length))
                return static_cast<int>(k);
        }
        return -1;
    }
    uint32_t output = 0;
    if (!*cons)
        return -1;
    for (; *cons >= '0' && *cons <= '9' && output < a->nout; cons++)
        output = output * 10 + static_cast<uint32_t>(*cons - '0');
    if (output >= a->nout)
        return -1;
    return static_cast<int>(output);
}

/* the name of a register variable's register, where operand e is one */
static const char *asm_operand_register(Context *c, uint32_t e)
{
    if (node_at(c, e)->op != AstNodeVariable)
        return nullptr;
    const Sym *y = &c->syms[node_at(c, e)->a];
    if (y->sc != AstStorageRegister || !y->attrs || !c->attr[y->attrs].asmname)
        return nullptr;
    return c->strs[c->attr[y->attrs].asmname - 1].s;
}

static frontend::AssemblyTied asm_tied_operand(Context *c, uint32_t e,
                                               bool printed)
{
    const AstQualifiedType type = node_at(c, e)->ty;
    frontend::AssemblyTied tied = {.printed = printed};
    if (type_is_integer(c, type) || type_is_pointer(c, type))
        tied.domain = frontend::AssemblyDomain::Integer;
    else if (type_is_float(c, type))
        tied.domain = frontend::AssemblyDomain::Floating;
    if (type_complete(c, type))
        tied.size = type_size(c, type);
    return tied;
}

/* clang's checks of a whole asm statement at loc: what the template names,
   the inputs tied to outputs, the operands' registers against the clobbers.
   printed: room for a flag of each operand */
static void asm_statement_check(Context *c, const AstAsmStatement *a,
                                uint32_t template_loc, bool *printed)
{
    const uint32_t operands = a->nout + a->nin;
    uint32_t read = 0; /* the outputs that are read too have a number more */

    for (uint32_t i = 0; i < a->nout; i++)
        if (a->ops[i].constraint && *c->strs[a->ops[i].constraint - 1].s == '+')
            read++;
    const char *text = "";
    if (a->tmpl && a->extended)
        text = c->strs[a->tmpl - 1].s;
    frontend::AssemblyReference reference;
    while (frontend::assembly_reference_next(text, reference)) {
        switch (reference.fault) {
        case frontend::AssemblyFault::None:
            break;
        case frontend::AssemblyFault::Unterminated:
            report_error(c, template_loc,
                         "unterminated symbolic operand name in inline "
                         "assembly string");
            return;
        case frontend::AssemblyFault::Empty:
            report_error(c, template_loc,
                         "empty symbolic operand name in inline assembly "
                         "string");
            return;
        case frontend::AssemblyFault::Escape:
            report_error(c, template_loc,
                         "invalid %% escape in inline assembly string");
            return;
        }
        uint32_t named = operands + a->nlabel + read;
        if (!reference.name && reference.number >= named) {
            report_error(c, template_loc,
                         "invalid operand number in inline asm string");
            return;
        }
        if (!reference.name)
            named = reference.number;
        for (uint32_t i = 0; reference.name && i < operands + a->nlabel; i++) {
            uint32_t name = 0;
            if (i < operands)
                name = a->ops[i].name;
            else
                name = c->labels[a->labels[i - operands]].name;
            if (name && port::intern_ents[name].len == reference.length &&
                !memcmp(port::intern_ents[name].s, reference.name,
                        reference.length)) {
                named = i;
                break;
            }
        }
        if (named >= operands + a->nlabel + read) {
            report_error(c, template_loc,
                         "unknown symbolic operand name in inline "
                         "assembly string");
            return;
        }
        if (named < operands)
            printed[named] = true;
    }
    for (uint32_t i = a->nout; i < operands; i++) {
        const uint32_t e = a->ops[i].expr;
        const int tied = asm_tied_output(c, a, i);
        if (tied < 0 || (node_at(c, e)->flags & AstNodeFlagError))
            continue;
        const uint32_t output = a->ops[tied].expr;
        for (uint32_t k = a->nout; k < i; k++)
            if (asm_tied_output(c, a, k) == tied) {
                report_error(c, node_at(c, e)->loc,
                             "more than one input constraint matches the "
                             "same output '%d'",
                             tied);
                return;
            }
        const AstQualifiedType to =
            ast_type_unqualified(node_at(c, output)->ty);
        const AstQualifiedType from = ast_type_unqualified(node_at(c, e)->ty);
        /* (a typedef's alignment makes no other type) */
        if (to == from || type_is_compatible(c, to, from))
            continue;
        Value value = {};
        const bool constant = eval(c, e, &value);
        const frontend::AssemblyTie valid =
            frontend::assembly_tie(asm_tied_operand(c, e, printed[i]),
                                   asm_tied_operand(c, output, printed[tied]),
                                   frontend::assembly_output_in_register(
                                       c->strs[a->ops[tied].constraint - 1].s),
                                   constant);
        if (valid == frontend::AssemblyTie::Impossible) {
            report_error(c, node_at(c, output)->loc,
                         "impossible constraint in asm: cannot store "
                         "value into a register");
            return;
        }
        if (valid == frontend::AssemblyTie::Mismatch) {
            report_error(c, node_at(c, e)->loc,
                         "unsupported inline asm: input with type '%s' "
                         "matching output with type '%s'",
                         tyname(c, node_at(c, e)->ty),
                         tyname(c, node_at(c, output)->ty));
            return;
        }
    }
}

/* locs: the clobbers' locations */
static void asm_clobber_conflict_check(Context *c, const AstAsmStatement *a,
                                       const IdList &locs)
{
    for (uint32_t i = 0; i < a->nout + a->nin; i++) {
        const AstAsmOperand *o = &a->ops[i];
        if (!o->constraint)
            continue;
        const char *reg = asm_operand_register(c, o->expr);
        if (!reg)
            reg = frontend::assembly_letter_register(
                target_is_x86_64(c), c->strs[o->constraint - 1].s);
        for (uint32_t k = 0; reg && k < a->nclob; k++) {
            if (!a->clob[k] ||
                !frontend::assembly_same_register(
                    target_is_x86_64(c), c->strs[a->clob[k] - 1].s, reg))
                continue;
            report_error(c, locs[k],
                         "asm-specifier for input or output variable "
                         "conflicts with asm clobber list");
            return;
        }
    }
}

uint32_t asm_statement_parse(Context *c, bool toplevel)
{
    uint32_t loc = tok(c)->loc, ai = c->nasm++, n = 0;
    AstAsmStatement *a = &c->asms[ai];

    if (token_keyword(tok(c)) ==
        KW_asm) /* (clang -pedantic: the GNU spelling) */
        report_extension(at_token(c, "asm"), "language-extension-token",
                         warning_group_pedantic, loc, "extension used");
    IdList outs{}, ins{}, clob{}, clobber_locs{}, labs{}, label_locs{};
    int pending = 0;
    bool invalid = false;

    memset(a, 0, sizeof(*a));
    next(c);
    for (;;) {
        int kw = token_keyword(tok(c));
        const char *qualifier = "";
        auto *seen = &a->vol;

        if (kw == KW_volatile || kw == KW___volatile__ || kw == KW___volatile)
            qualifier = "volatile", seen = &a->vol;
        else if (kw == KW_inline || kw == KW___inline__ || kw == KW___inline)
            qualifier = "inline", seen = &a->inl;
        else if (kw == KW_goto)
            qualifier = "goto", seen = &a->go;
        else
            break;
        /* clang: a qualifier is given once, and means nothing outside a function */
        if (*seen)
            report_error(c, tok(c)->loc, "duplicate asm qualifier '%s'",
                         qualifier);
        else if (toplevel)
            report_error(c, tok(c)->loc,
                         "meaningless '%s' on asm outside function", qualifier);
        *seen = 1;
        next(c);
    }
    id_list_init(c, &outs), id_list_init(c, &ins), id_list_init(c, &clob),
        id_list_init(c, &clobber_locs), id_list_init(c, &labs),
        id_list_init(c, &label_locs);
    token_expect(c, lex::LexTokenLeftParen, "'('");
    const uint32_t template_loc = tok(c)->loc;
    const int errors = c->errors;
    a->tmpl = asm_string_parse(c);
    if (!toplevel && asm_colons_parse(c, &pending)) {
        a->extended = 1;
        if (!pending)
            asm_operands_parse(c, &outs, nullptr, &invalid);
        if (asm_colons_parse(c, &pending)) {
            if (!pending)
                asm_operands_parse(c, &ins, &outs, &invalid);
            if (asm_colons_parse(c, &pending)) {
                if (!pending && !token_is(c, lex::LexTokenColon) &&
                    !token_is(c, lex::LexTokenColonColon) &&
                    !token_is(c, lex::LexTokenRightParen)) {
                    do {
                        uint32_t clobber_loc = tok(c)->loc,
                                 clobber =
                                     asm_word_parse(c, "clobber", &invalid);
                        const char *name = "";

                        if (clobber)
                            name = c->strs[clobber - 1].s;
                        if (clobber && !invalid &&
                            strcmp(name, "memory") != 0 &&
                            strcmp(name, "cc") != 0 &&
                            strcmp(name, "unwind") != 0 &&
                            !asm_register_name_is_known(c, name)) {
                            invalid = true; /* (clang: one per statement) */
                            report_error(c, clobber_loc,
                                         "unknown register name '%s' in asm",
                                         name);
                        }
                        if (clobber)
                            clobber = asm_register_word(c, clobber);
                        id_list_append(&clob, clobber);
                        id_list_append(&clobber_locs, clobber_loc);
                    } while (token_accept(c, lex::LexTokenComma));
                }
            }
        }
    }
    /* the labels are an asm goto's, which has one at least */
    if (a->go && a->extended) {
        if (pending || token_accept(c, lex::LexTokenColon)) {
            asm_labels_parse(c, &labs, &label_locs);
        } else {
            report_error(c, tok(c)->loc, "expected ':'");
            recovery_skip_close(c, -1);
        }
    } else if (pending) {
        report_error(c, tok(c)->loc, "expected ')'");
        recovery_skip_close(c, -1);
    }
    token_expect(c, lex::LexTokenRightParen, "')'");
    a = &c->asms[ai];
    a->nout = outs.size() / 3;
    a->nin = ins.size() / 3;
    a->ops = static_cast<AstAsmOperand *>(
        heap_allocate(c, (a->nout + a->nin + 1) * sizeof(AstAsmOperand)));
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
                report_error(
                    c, node_at(c, a->ops[i].expr)->loc,
                    "duplicate use of asm operand name \"%.*s\"",
                    static_cast<int>(port::intern_ents[a->ops[i].name].len),
                    port::intern_ents[a->ops[i].name].s);
                break;
            }
    a->nclob = clob.size();
    a->clob = static_cast<uint32_t *>(
        heap_allocate(c, (clob.size() + 1) * sizeof(uint32_t)));
    std::ranges::copy(clob, a->clob);
    a->nlabel = labs.size();
    a->labels = static_cast<uint32_t *>(
        heap_allocate(c, (labs.size() + 1) * sizeof(uint32_t)));
    std::ranges::copy(labs, a->labels);
    /* (clang: a label's name is one of the operands' too) */
    for (uint32_t i = 0; i < a->nlabel; i++) {
        const uint32_t name = c->labels[a->labels[i]].name;
        bool taken = false;
        for (uint32_t k = 0; k < a->nout + a->nin; k++)
            taken = taken || a->ops[k].name == name;
        for (uint32_t k = 0; k < i; k++)
            taken = taken || a->labels[k] == a->labels[i];
        if (taken)
            report_error(c, label_locs[i],
                         "duplicate use of asm operand name \"%.*s\"",
                         static_cast<int>(port::intern_ents[name].len),
                         port::intern_ents[name].s);
    }
    if (c->errors == errors) {
        asm_clobber_conflict_check(c, a, clobber_locs);
        const size_t flags = a->nout + a->nin + 1;
        bool *printed = static_cast<bool *>(heap_allocate(c, flags));
        memset(printed, 0, flags);
        asm_statement_check(c, a, template_loc, printed);
    }
    token_expect_semicolon(c, "after asm statement");
    n = statement_new(c, AstNodeAsm, loc, ai, 0, 0);
    return n;
}

bool token_at_asm(Context *c)
{
    int kw = token_keyword(tok(c));

    return kw == KW_asm || kw == KW___asm__ || kw == KW___asm;
}

/* clang: an unknown identifier at the start of a statement that is a typo of a
   keyword ("retur x;", "stati int n;") is reported with the keyword and parsed as
   it (decls: a declaration may stand here).  Only before a token that cannot go on
   an expression, so a valid statement costs a lookup */
static bool statement_keyword_typo(Context *c, bool decls)
{
    pp::Ptok *t = tok(c);
    uint32_t kw = 0;
    int k = 0;

    if (t->kind != lex::LexTokenIdentifier || token_keyword(t) ||
        symbol_lookup(c, t->id)) /* declared: no peek */
        return false;
    k = token_peek(c, 1)->kind;
    if (k != lex::LexTokenIdentifier && k != lex::LexTokenNumber &&
        k != lex::LexTokenCharacter && !token_kind_is_string(k) &&
        k != lex::LexTokenLeftBrace && k != lex::LexTokenSemicolon &&
        k != lex::LexTokenStar)
        return false;
    t = tok(c);
    if (!(kw = typo_keyword_find(c, t->id, CcTypoKeywordsStatement)))
        return false;
    if (!decls &&
        (keyword_class[keyword_map[kw]] & CcKeywordClassStartsDeclaration))
        return false;
    undeclared_report(c, "use of undeclared identifier", t->id, t->loc, false,
                      CcTypoKeywordsStatement, &kw);
    tok(c)->id = kw;
    return true;
}

/* "size_t n = 1;", "FILE *fp;" with the type's header missing: clang reports the
   undeclared identifier and then each declarator's uses; vcc parses a declaration of an
   invalid type, so the uses say nothing more.  Only where an expression cannot go on
   (a name after a name), or "T *p" with T a standard type (frontend/cplusplus/c/libnames.h) */
static VCOLD VNOINLINE bool statement_undeclared_type_declaration(Context *c,
                                                                  IdList *items)
{
    const pp::Ptok *t = tok(c);
    int i = 1, k = 0;

    if (symbol_lookup(c, t->id) || (t->flags & pp::PpTokenFlagFromMacro))
        return false;
    if (token_peek(c, 1)->kind == lex::LexTokenStar) {
        if (!library_header(c, t->id))
            return false;
        i = 2;
    }
    if (token_peek(c, i)->kind != lex::LexTokenIdentifier ||
        token_keyword(token_peek(c, i)))
        return false;
    k = token_peek(c, i + 1)->kind;
    if (k != lex::LexTokenEqual && k != lex::LexTokenSemicolon &&
        k != lex::LexTokenComma && k != lex::LexTokenLeftSquare)
        return false;
    c->undecl_ty = 1;
    declaration_parse(c, items, false);
    c->undecl_ty = 0;
    return true;
}

/* the ';' after a part (e) of a for header; clang when it is missing: reported
   (unless e was invalid), then the rest of the part skipped up to a ';' or the ')' */
static void statement_for_semicolon_expect(Context *c, uint32_t e)
{
    if (token_accept(c, lex::LexTokenSemicolon)) [[likely]]
        return;
    if (!e || !node_is_error(c, e))
        token_expect_semicolon(c, "in 'for' statement specifier");
    recovery_skip_close(c, -1);
    token_accept(c, lex::LexTokenSemicolon);
}

/* one declaration or statement of a block (at loc), appended to items */
static void compound_statement_item_parse(Context *c, uint32_t loc,
                                          IdList *items, bool se,
                                          uint32_t *sedone)
{
    if (se &&
        items->size() >
            *sedone) { /* a statement expression: the one before was not the last */
        uint32_t ls = (*items)[items->size() - 1];

        while (node_at(c, ls)->op == AstNodeLabel)
            ls = node_at(c, ls)->c;
        if (node_at(c, ls)->op == AstNodeExpression && node_at(c, ls)->a)
            unused_set_only_check(c, node_at(c, ls)->a),
                unused_value_check(c, node_at(c, ls)->a, false);
        *sedone = items->size();
    }
    if (token_is(c, lex::LexTokenEof)) {
        report(c, "error", pp::main_file_end(c->p), nullptr, 0, nullptr, 0,
               "expected '}'");
        report_note(c, loc, "to match this '{'");
        longjmp(c->bail, 1);
    }
    if (token_is_keyword(c, KW___extension__) &&
        token_is_declaration_start(c, token_peek(c, 1))) {
        next(c);
        c->in_extension++;
        compound_statement_item_parse(c, loc, items, se, sedone);
        c->in_extension--;
        return;
    }
    if (token_is_keyword(c, KW___attribute__) ||
        token_is_keyword(c, KW___attribute) || token_at_standard_attribute(c)) {
        Attrs a = {};

        attribute_list_parse(c, &a);
        musttail_attribute_note(c, &a);
        if (token_accept(c, lex::LexTokenSemicolon))
            return; /* [[fallthrough]]; */
        if (token_is_declaration_start(c, tok(c))) {
            c->pend = a;
            c->has_pend = true;
            declaration_parse(c, items, false);
            return;
        }
    }
    if (token_is_declaration_start(c, tok(c)) &&
        !(token_is(c, lex::LexTokenIdentifier) &&
          token_peek(c, 1)->kind == lex::LexTokenColon)) {
        declaration_parse(c, items, false);
        return;
    }
    if (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)) &&
        statement_keyword_typo(c, true) &&
        token_is_declaration_start(c, tok(c))) {
        declaration_parse(c, items, false);
        return;
    }
    if (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)) &&
        (token_peek(c, 1)->kind == lex::LexTokenIdentifier ||
         token_peek(c, 1)->kind == lex::LexTokenStar) &&
        statement_undeclared_type_declaration(c, items))
        return;
    c->se_direct = se;
    uint32_t n = statement_parse(c);

    if (node_at(c, n)->op == AstNodeBlock && node_at(c, n)->aux == 1) {
        /* A flat label list is part of this block: in particular, its last
		 * labeled expression still supplies a statement expression's value. */
        for (uint32_t i = 0; i < node_at(c, n)->c; i++)
            id_list_append(items, c->lists[node_at(c, n)->b + i]);
    } else {
        id_list_append(items, n);
    }
}

uint32_t compound_statement_parse(Context *c, AstQualifiedType *last)
{
    uint32_t loc = tok(c)->loc, n = 0, sedone = 0;
    uint8_t fp_state = c->fp_state;
    IdList items{}, locals{};

    id_list_init(c, &items);
    id_list_init(c, &locals);
    token_expect(c, lex::LexTokenLeftBrace, "'{'");
    scope_open(c);
    /* __label__ a, b; */
    while (token_is_keyword(c, KW___label__)) {
        next(c);
        do {
            uint32_t l = 0;

            if (!token_is(c, lex::LexTokenIdentifier))
                report_fatal(c, tok(c)->loc, "expected identifier");
            l = c->nlabel++;
            memset(&c->labels[l], 0, sizeof(Label));
            c->labels[l].name = tok(c)->id;
            c->labels[l].loc = tok(c)->loc;
            c->labels[l].local = 1;
            c->labels[l].shadow = scope_get(c->ldir, tok(c)->id);
            *scope_slot(c, c->ldir, tok(c)->id) = l;
            id_list_append(&locals, l);
            next(c);
        } while (token_accept(c, lex::LexTokenComma));
        token_expect_semicolon(c, "at end of declaration");
    }
    {
        RecoveryPoint r{};

        recovery_save(c, &r);
        if (VSETJMP(r.jb))
            recovery_restore(
                c, &r,
                CcRecoveryBlock); /* after a parse error: on with the next statement */
        while (!token_is(c, lex::LexTokenRightBrace)) {
            c->fp_state_throughout &= c->fp_state;
            compound_statement_item_parse(
                c, loc, &items, last != nullptr,
                &sedone); /* (sedone: in memory across the longjmp) */
        }
        recovery_pop(c, &r);
    }
    /* (before the token behind the '}' and a #pragma STDC in front of that) */
    c->fp_state = fp_state, c->fp_state_block = c->fp_state_seen;
    /* (the code generator asks once per function: OFF may spread to the statements around its
       block, which are then not fused, but ON may not) */
    if (!(c->fp_state_throughout & AstBodyFlagContraction))
        c->fp_state_block &= static_cast<uint8_t>(~AstBodyFlagContraction);
    next(c);
    if (last) {
        *last = type_basic(AstTypeVoid);
        uint32_t ls = 0;
        if (!items.empty()) {
            ls = items[items.size() - 1];
        } else {
            ls = 0;
        }

        while (
            ls &&
            node_at(c, ls)->op ==
                AstNodeLabel) /* clang: a labeled statement gives its value */
            ls = node_at(c, ls)->c;
        if (ls && node_at(c, ls)->op == AstNodeExpression &&
            node_at(c, ls)->a) {
            uint32_t e = conversion_decay(c, node_at(c, ls)->a);

            *last = ast_type_unqualified(node_at(c, e)->ty);
        }
    }
    for (uint32_t i = locals.size(); i-- > 0;) {
        Label *l = &c->labels[locals[i]];

        *scope_slot(c, c->ldir, l->name) = l->shadow;
    }
    scope_close(c);
    n = statement_new(c, AstNodeBlock, loc, 0, id_list_freeze(c, &items),
                      items.size());
    return n;
}

/* the body of an if, switch or loop: a block of its own (C99 6.8.4p3, 6.8.5p5) */
static uint32_t statement_sub_parse(Context *c)
{
    uint32_t n = 0;

    if (c->o->std != 89)
        scope_open(c);
    n = statement_parse(c);
    if (c->o->std != 89)
        scope_close(c);
    return n;
}

/* what follows a label, case or default: nothing before '}', a declaration (C23) or a statement */
static uint32_t labeled_statement_body_parse(Context *c, uint32_t loc)
{
    if (token_is(
            c,
            lex::
                LexTokenRightBrace)) /* label at end of compound statement (C23) */
        return statement_new(c, AstNodeExpression, loc, 0, 0, 0);
    uint32_t dl = tok(c)->loc;
    bool pend = false;

    if (token_is_keyword(c, KW___attribute__) ||
        token_is_keyword(c, KW___attribute)) {
        Attrs a = {};

        attribute_list_parse(c, &a);
        musttail_attribute_note(c, &a);
        if (token_accept(c, lex::LexTokenSemicolon))
            return statement_new(c, AstNodeExpression, loc, 0, 0,
                                 0); /* fallthrough; */
        if (!token_is_declaration_start(c, tok(c)))
            return statement_parse(c);
        c->pend = a, c->has_pend = true, pend = true; /* VUNUSED int x; */
    }
    if (pend || (token_is_declaration_start(c, tok(c)) &&
                 !(token_is(c, lex::LexTokenIdentifier) &&
                   token_peek(c, 1)->kind == lex::LexTokenColon))) {
        IdList items{};

        if (keyword_map != keyword_map_c23)
            report_warning(
                c, "c23-extensions", true, nullptr, dl, nullptr, 0, nullptr, 0,
                "label followed by a declaration is a C23 extension");
        id_list_init(c, &items);
        declaration_parse(c, &items, false);
        /* Declaration packing does not introduce a lexical scope. */
        uint32_t n = statement_new(c, AstNodeBlock, loc, 0,
                                   id_list_freeze(c, &items), items.size());

        node_at(c, n)->aux = 1;
        return n;
    }
    return statement_parse(c);
}

/* Flat label sequences are one block, not a chain of recursive statements.
 * This also bounds recursion in the semantic and machine-code AST walkers. */
static bool token_at_label(Context *c)
{
    return token_is_keyword(c, KW_case) || token_is_keyword(c, KW_default) ||
           (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)) &&
            token_peek(c, 1)->kind == lex::LexTokenColon);
}

/* Wide switches currently retain case bounds in signed Int128 storage.  The
 * source signedness must be checked before that storage loses it. */
static void statement_case_constant(Context *c, I128 *value)
{
    uint32_t n = 0;
    if (constant_expression_parse(c, value, &n) && c->switch_ty &&
        type_is_bitint(c, c->switch_ty) &&
        !type_is_signed(c, node_at(c, n)->ty) && *value < 0)
        report_error(c, node_at(c, n)->loc,
                     "wide integer constant is not representable in this "
                     "128-bit constant-expression context");
}

static uint32_t labeled_statement_head_parse(Context *c)
{
    pp::Ptok *t = tok(c);
    uint32_t loc = t->loc;
    int kw = token_keyword(t);

    switch (t->kind) {
    case lex::LexTokenIdentifier:
        if (!kw && token_peek(c, 1)->kind == lex::LexTokenColon) {
            uint32_t l = label_reference(c, t->id, loc), n = 0, s = 0;
            Attrs la = {};

            next(c), next(c);
            attribute_list_parse(c, &la);
            if (c->labels[l].defined)
                report_error(c, loc, "redefinition of label '%.*s'",
                             identifier_length(c->labels[l].name),
                             identifier_string(c->labels[l].name));
            s = 0;
            n = statement_new(c, AstNodeLabel, loc, l, 0, s);
            c->labels[l].defined = n;
            return n;
        }
        break;
    default:
        break;
    }
    switch (kw) {
    case KW_case: {
        I128 lo = 0, hi = 0;
        uint32_t s = 0, n = 0;

        uint32_t vloc = 0;

        next(c);
        vloc = tok(c)->loc;
        if (!c->in_switch)
            report_error(c, loc, "'case' statement not in switch statement");
        statement_case_constant(c, &lo);
        hi = lo;
        if (token_is(c, lex::LexTokenEllipsis)) {
            static constexpr const char *const g[] = {"pedantic", nullptr};

            if (!c->o->c2y)
                report_extension(at_token(c, "..."), "c2y-extensions", g,
                                 tok(c)->loc,
                                 "case ranges are a C2y extension");
            next(c);
            statement_case_constant(c, &hi);
        }
        token_expect(c, lex::LexTokenColon, "':'");
        if (c->switch_ty)
            lo = constant_truncate(c, lo, c->switch_ty),
            hi = constant_truncate(c, hi, c->switch_ty);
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
                    report(c, "error", vloc, nullptr, 0, nullptr, 0,
                           lo == hi && c->cases[i].lo == c->cases[i].hi
                               ? "duplicate case value '%s'"
                               : "duplicate case value '%s' in case range",
                           b);
                    report_note(c, c->cases[i].loc,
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
        n = statement_new(c, AstNodeCase, loc, c->nipool, c->nipool + 1, s);
        c->nipool += 2;
        return n;
    }
    case KW_default: {
        uint32_t s = 0;

        next(c);
        token_expect(c, lex::LexTokenColon, "':'");
        if (!c->in_switch)
            report_error(c, loc, "'default' statement not in switch statement");
        c->sw_default = true;
        s = 0;
        if (c->uv_any & 1)
            c->uv_any |= 8;
        return statement_new(c, AstNodeDefault, loc, 0, 0, s);
    }
    default:
        return 0;
    }
}

static uint32_t labeled_statement_parse(Context *c, bool sed)
{
    IdList labels{};
    uint32_t loc = tok(c)->loc, last = 0, body = 0;
    bool named = true;

    id_list_init(c, &labels);
    do {
        last = labeled_statement_head_parse(c);
        named &= node_at(c, last)->op == AstNodeLabel;
        id_list_append(&labels, last);
    } while (token_at_label(c));
    c->se_direct = sed;
    body = labeled_statement_body_parse(c, node_at(c, last)->loc);
    if (node_at(c, body)->op == AstNodeBlock && node_at(c, body)->aux == 1) {
        /* Keep labeled declarations in the enclosing block, including all
		 * declarators and their cleanup/stack lifetimes. */
        for (uint32_t i = 0; i < node_at(c, body)->c; i++)
            id_list_append(&labels, c->lists[node_at(c, body)->b + i]);
    } else if (sed && named) {
        /* In a statement expression the value is the final expression,
		 * with its labels emitted immediately before it. */
        id_list_append(&labels, body);
    } else {
        node_at(c, last)->c = body;
    }
    if (labels.size() == 1)
        return last;
    uint32_t n = statement_new(c, AstNodeBlock, loc, 0,
                               id_list_freeze(c, &labels), labels.size());

    node_at(c, n)->aux =
        1; /* synthetic label list, flattened by cc_compound_statement_item_parse */
    return n;
}

uint32_t statement_parse(Context *c)
{
    pp::Ptok *t = tok(c);
    uint32_t loc = t->loc;
    int kw = token_keyword(t);
    bool sed =
        c->se_direct; /* a statement of a statement expression's body: checked there (not the last) */

    c->se_direct = 0;
    if (port::
            stack_guard_low()) /* { { { ... and if/while bodies nest statements (cc_scope_open's limit may come later) */
        report_fatal(c, loc, "statements nested too deeply");
    if (token_at_label(c))
        return labeled_statement_parse(c, sed);
    switch (t->kind) {
    case lex::LexTokenLeftBrace:
        return compound_statement_parse(c, nullptr);
    case lex::LexTokenLeftSquare:
        if (token_at_standard_attribute(
                c)) { /* [[fallthrough]]; and friends: no effect on the statement */
            Attrs a = {};

            attribute_list_parse(c, &a);
            musttail_attribute_note(c, &a);
            return statement_parse(c);
        }
        break;
    case lex::LexTokenSemicolon:
        next(c);
        return statement_new(c, AstNodeExpression, loc, 0, 0, 0);
    default:
        break;
    }
    switch (kw) {
    case KW_if: {
        uint32_t cnd = 0, th = 0, el = 0;

        next(c);
        if (c->o->std != 89)
            scope_open(
                c); /* C99 6.8.4p3: a selection statement is a block, and so is each substatement */
        cnd = statement_condition_parse(c, "if");
        {
            /* clang: runtime-behaviour warnings only in reachable code */
            Value cv{};
            int k = 0;
            if (eval(c, cnd, &cv) && cv.kind == CcValueInteger) {
                k = static_cast<int>(cv.i != 0);
            } else {
                k = -1;
            }
            uint32_t rp = c->previous.loc, tb = tok(c)->loc, eb = 0, n = 0;

            c->cnd++;
            c->dead += k == 0;
            th = statement_sub_parse(c);
            c->dead -= k == 0;
            node_span_set(c, th,
                          tb); /* (for -Wsometimes-uninitialized's notes) */
            if (token_is_keyword(c, KW_else)) {
                next(c);
                eb = tok(c)->loc;
                c->dead += k == 1;
                el = statement_sub_parse(c);
                c->dead -= k == 1;
                node_span_set(c, el, eb);
            }
            c->cnd--;
            if (c->o->std != 89)
                scope_close(c);
            n = statement_new(c, AstNodeIf, loc, cnd, th, el);
            c->span[n] = VCC_LITERAL(diag::Span, loc, rp);
            return n;
        }
    }
    case KW_while: {
        uint32_t cnd = 0, body = 0;

        next(c);
        if (c->o->std != 89)
            scope_open(c);
        cnd = statement_condition_parse(c, "while");
        c->in_loop++;
        c->cnd++, body = statement_sub_parse(c), c->cnd--;
        c->in_loop--;
        if (c->o->std != 89)
            scope_close(c);
        return statement_new(c, AstNodeWhile, loc, cnd, body, 0);
    }
    case KW_do: {
        uint32_t cnd = 0, body = 0;

        next(c);
        if (c->o->std != 89)
            scope_open(c);
        c->in_loop++;
        c->cnd++, body = statement_sub_parse(c), c->cnd--;
        c->in_loop--;
        if (!token_is_keyword(c, KW_while))
            report_fatal(c, tok(c)->loc, "expected 'while' in do/while loop");
        next(c);
        cnd = statement_condition_parse(c, "while");
        if (c->o->std != 89)
            scope_close(c);
        token_expect_semicolon(c, "after do/while statement");
        return statement_new(c, AstNodeDo, loc, cnd, body, 0);
    }
    case KW_for: {
        uint32_t init = 0, cnd = 0, step = 0, body = 0, n = 0;
        IdList sb{};
        RecoveryPoint r{};
        uint32_t open = 0;

        next(c);
        open = tok(c)->loc;
        if (!token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
            token_expect_left_paren_fail(c, "for");
        next(c);
        if (c->o->std != 89)
            scope_open(c);
        recovery_save(c, &r);
        if (VSETJMP(r.jb)) { /* an error in the header: on with the body */
            recovery_restore(c, &r, CcRecoveryForHead);
            init = cnd = step = 0;
            goto for_body;
        }
        c->for_head = true;
        if (token_is_declaration_start(c, tok(c))) {
            IdList items{};

            id_list_init(c, &items);
            declaration_parse(c, &items, false);
            init = statement_new(c, AstNodeBlock, loc, 0,
                                 id_list_freeze(c, &items), items.size());
        } else {
            uint32_t e = 0;

            if (!token_is(c, lex::LexTokenSemicolon))
                init =
                    statement_new(c, AstNodeExpression, loc, e = expr(c), 0, 0);
            statement_for_semicolon_expect(c, e);
        }
        if (!token_is(c, lex::LexTokenSemicolon)) {
            cnd = conversion_decay(c, expr(c));
            statement_assignment_condition_warn(c, cnd);
            cnd = condition_scalar(c, cnd, "for");
        }
        statement_for_semicolon_expect(c, cnd);
        c->for_head = false;
        if (!token_is(c, lex::LexTokenRightParen))
            step = expr(c);
        token_expect_close(c, lex::LexTokenRightParen, open, step);
    for_body:
        recovery_pop(c, &r);
        c->in_loop++;
        c->cnd++, body = statement_sub_parse(c), c->cnd--;
        c->in_loop--;
        if (init && node_at(c, init)->op == AstNodeExpression &&
            node_at(c, init)
                ->a) /* clang's ActOnForStmt: the first and third clauses */
            unused_set_only_check(c, node_at(c, init)->a),
                unused_value_check(c, node_at(c, init)->a, false);
        if (step)
            unused_set_only_check(c, step);
        if (c->o->std != 89)
            scope_close(c);
        id_list_init(c, &sb);
        id_list_append(&sb, step);
        id_list_append(&sb, body);
        n = statement_new(c, AstNodeFor, loc, init, cnd,
                          id_list_freeze(c, &sb));
        return n;
    }
    case KW_switch: {
        uint32_t cnd = 0, body = 0, open = 0;
        AstQualifiedType et = 0;
        AstQualifiedType saved = c->switch_ty;

        next(c);
        if (c->o->std != 89)
            scope_open(c);
        open = tok(c)->loc;
        if (!token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
            token_expect_left_paren_fail(c, "switch");
        next(c);
        cnd = expr(c);
        et = node_at(c, cnd)->ty;
        while (node_at(c, cnd)->op == AstNodeCast && node_at(c, cnd)->a &&
               !c->span[cnd].e &&
               type_kind(c, node_at(c, node_at(c, cnd)->a)->ty) == AstTypeEnum)
            cnd = node_at(c, cnd)->a,
            et = node_at(c, cnd)
                     ->ty; /* -Wswitch looks at the enum before promotion */
        cnd = node_rvalue(c, cnd);
        token_expect_close(c, lex::LexTokenRightParen, open, cnd);
        if (!type_is_integer(c, node_at(c, cnd)->ty)) {
            diag::Span r = node_range(c, cnd);

            report(
                c, "error", loc, &r, 1, nullptr, 0,
                "statement requires expression of integer type ('%s' invalid)",
                tyname(c, node_at(c, cnd)->ty));
        }
        c->switch_ty = node_at(c, cnd)->ty;
        c->in_switch++;
        {
            uint32_t sb = c->case_base;
            bool sd = c->sw_default;

            c->case_base = c->cases.size();
            c->sw_default = false;
            c->cnd++, body = statement_sub_parse(c), c->cnd--;
            if (!c->sw_default && type_kind(c, et) == AstTypeEnum)
                statement_switch_enum_warn(c, et, cnd);
            if (!c->sw_default) {
                Value cv{};

                if (eval(c, cnd, &cv) && cv.kind == CcValueInteger) {
                    bool hit = false;

                    for (uint32_t i = c->case_base; i < c->cases.size() && !hit;
                         i++)
                        hit = cv.i >= c->cases[i].lo && cv.i <= c->cases[i].hi;
                    if (!hit) {
                        diag::Span r = node_range(c, cnd);

                        if (type_is_signed(c, node_at(c, cnd)->ty))
                            report(c, "warning", r.b, nullptr, 0, nullptr, 0,
                                   "no case matching constant switch "
                                   "condition '%lld'",
                                   static_cast<long long>(cv.i));
                        else
                            report(c, "warning", r.b, nullptr, 0, nullptr, 0,
                                   "no case matching constant switch "
                                   "condition '%llu'",
                                   static_cast<unsigned long long>(cv.i));
                    }
                }
            }
            statement_switch_duplicates_check(c);
            c->cases.resize(c->case_base), c->case_base = sb;
            c->sw_default = sd;
        }
        c->in_switch--;
        c->switch_ty = saved;
        if (c->o->std != 89)
            scope_close(c);
        return statement_new(c, AstNodeSwitch, loc, cnd, body, 0);
    }
    case KW_break:
        next(c);
        if (!c->in_loop && !c->in_switch)
            report_error(c, loc,
                         "'break' statement not in loop or switch statement");
        token_expect_semicolon(c, "after break statement");
        return statement_new(c, AstNodeBreak, loc, 0, 0, 0);
    case KW_continue:
        next(c);
        if (!c->in_loop)
            report_error(c, loc, "'continue' statement not in loop statement");
        token_expect_semicolon(c, "after continue statement");
        return statement_new(c, AstNodeContinue, loc, 0, 0, 0);
    case KW_return: {
        static constexpr const char *const return_group[] = {"return-type",
                                                             nullptr};
        uint32_t e = 0;
        AstQualifiedType rt = 0;
        if (c->fn) {
            rt = type_at(c, c->syms[c->fn].ty)->base;
        } else {
            rt = type_basic(AstTypeInt);
        }

        uint32_t musttail = c->musttail_loc;

        c->musttail_loc = 0;
        next(c);
        if (musttail && token_is(c, lex::LexTokenSemicolon))
            musttail_return_check(c, 0, loc, musttail);
        if (!token_is(c, lex::LexTokenSemicolon)) {
            c->in_musttail = musttail != 0;
            uint32_t operand = expr(c);

            c->in_musttail = false;
            if (musttail)
                musttail_return_check(c, operand, loc, musttail);
            e = conversion_decay(c, operand);
            if (!type_is_void(c, rt) && !type_is_void(c, node_at(c, e)->ty)) {
                if (!(type_is_record(c, rt) && !type_is_complex(c, rt))) {
                    e = conversion_apply_as(c, e, rt, CcConversionContextReturn,
                                            loc);
                }
            } else if (!type_is_void(c, rt) &&
                       type_is_void(c, node_at(c, e)->ty) &&
                       !(node_at(c, e)->flags & AstNodeFlagError)) {
                diag::Span r = node_range(c, e);
                std::array<char, 256> f{};

                snprintf(f.data(), sizeof f, "%s",
                         tyname(c, node_at(c, e)->ty)); /* tyname: one buffer */
                report(c, "error", r.b, &r, 1, nullptr, 0,
                       "returning '%s' from a function with incompatible "
                       "result type '%s'",
                       f.data(), tyname(c, rt));
            } else if (type_is_void(c, rt) &&
                       !type_is_void(c, node_at(c, e)->ty) && c->fn &&
                       !(node_at(c, e)->flags & AstNodeFlagError)) {
                diag::Span r = node_range(c, e);

                report_flag_error(
                    c, "return-mismatch", return_group, loc, &r, 1,
                    "void function '%.*s' should not return a value",
                    identifier_length(c->syms[c->fn].name),
                    identifier_string(c->syms[c->fn].name));
            } else if (type_is_void(c, rt) && c->fn) /* (clang -pedantic) */
                report_extension(
                    c, "pedantic", nullptr, loc,
                    "void function '%.*s' should not return void expression",
                    identifier_length(c->syms[c->fn].name),
                    identifier_string(c->syms[c->fn].name));
        } else if (c->fn && !type_is_void(c, rt) && !c->o->implicit_int) {
            report_flag_error(c, "return-mismatch", return_group, loc, nullptr,
                              0,
                              "non-void function '%.*s' should return a value",
                              identifier_length(c->syms[c->fn].name),
                              identifier_string(c->syms[c->fn].name));
        }
        if ((e && node_is_error(c, e)) && !token_is(c, lex::LexTokenSemicolon))
            [[unlikely]]
            recovery_skip_semicolon(
                c); /* clang: after an invalid expression, silently */
        else
            token_expect_semicolon(c, "after return statement");
        if (e && c->fn && !node_is_error(c, e))
            return_stack_address_check(c, e, false);
        if (c->fn && (c->syms[c->fn].flags & AstSymbolFlagNoreturn))
            report_warning(
                c, "invalid-noreturn", true, nullptr, loc, nullptr, 0, nullptr,
                0, "function '%.*s' declared 'noreturn' should not return",
                identifier_length(c->syms[c->fn].name),
                identifier_string(c->syms[c->fn].name));
        return statement_new(c, AstNodeReturn, loc, e, 0, 0);
    }
    case KW_goto:
        next(c);
        if (token_is(c, lex::LexTokenStar)) {
            uint32_t e = 0;

            report_extension(at_token(c, "*"), "gnu-label-as-value",
                             warning_group_gnu, tok(c)->loc,
                             "use of GNU indirect-goto extension");
            next(c);
            e = conversion_decay(c, expr(c));

            token_expect_semicolon(c, "after goto statement");
            return statement_new(c, AstNodeGotoIndirect, loc, e, 0, 0);
        }
        if (!token_is(c, lex::LexTokenIdentifier))
            report_fatal(c, tok(c)->loc, "expected identifier");
        {
            uint32_t l = label_reference(c, tok(c)->id, tok(c)->loc);

            next(c);
            token_expect_semicolon(c, "after goto statement");
            if (c->uv_any & 1)
                c->uv_any |=
                    8; /* (a jump past a later assignment: run the analysis) */
            return statement_new(c, AstNodeGoto, loc, l, 0, 0);
        }
    case KW_asm:
    case KW___asm__:
    case KW___asm:
        return asm_statement_parse(c, false);
    case KW___attribute__:
    case KW___attribute: {
        Attrs a = {};

        attribute_list_parse(c, &a);
        musttail_attribute_note(c, &a);
        if (token_accept(c, lex::LexTokenSemicolon))
            return statement_new(c, AstNodeExpression, loc, 0, 0,
                                 0); /* fallthrough etc. */
        return statement_parse(c);
    }
    default:
        break;
    }
    if (statement_keyword_typo(c, false))
        return statement_parse(c);
    if (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)) &&
        token_peek(c, 1)->kind == lex::LexTokenIdentifier &&
        !token_keyword(token_peek(c, 1)) && !symbol_lookup(c, tok(c)->id)) {
        /* "foo_t x;" with foo_t unknown: clang reports the identifier and skips the statement */
        undeclared_report(c, "use of undeclared identifier", tok(c)->id,
                          tok(c)->loc, false, 0, nullptr);
        while (!token_is(c, lex::LexTokenSemicolon) &&
               !token_is(c, lex::LexTokenRightBrace) &&
               !token_is(c, lex::LexTokenEof))
            next(c);
        token_accept(c, lex::LexTokenSemicolon);
        return statement_new(c, AstNodeExpression, loc, 0, 0, 0);
    }
    {
        int er = c->errors;
        uint32_t e = expr(c);

        if (!node_is_error(c, e) && c->errors == er)
            [[likely]] { /* (an invalid expression: reported already) */
            bool cmp = !c->in_stmtexpr && unused_comparison_check(c, e);

            if (!c->in_stmtexpr)
                unused_result_check(c, e, true);
            if (!sed)
                unused_set_only_check(c, e);
            if (!sed && !cmp &&
                !(c->in_stmtexpr && node_at(c, e)->op == AstNodeBinary &&
                  lex::token_is_comparison(node_at(c, e)->aux) &&
                  !(node_at(c, e)->flags &
                    (AstNodeFlagParenthesized | AstNodeFlagFromMacro))))
                unused_value_check(c, e, false);
        }
        if (!token_is(c, lex::LexTokenSemicolon) && node_is_error(c, e))
            [[unlikely]]
            recovery_skip_semicolon(
                c); /* clang: after an invalid expression, silently to the ';' */
        else
            token_expect_semicolon(c, "after expression");
        return statement_new(c, AstNodeExpression, loc, e, 0, 0);
    }
}

} // namespace cc

} // extern "C++"
