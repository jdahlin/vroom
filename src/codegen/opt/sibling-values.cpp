/*
 * sibling-values.c: bounded value numbering of pure expressions, to find an operation whose value an
 * operand or a nearby earlier statement already holds.
 *
 * em_sibling_values(e, n) asks it of the operands of one expression; em_block_value_reuse(e, block,
 * first, i, &from, &to) asks, for statement i of a block, whether a pure expression in it repeats the
 * value of an earlier local (reported as the node `from` that can be replaced by the symbol node
 * `to`); em_decl_reuse_values is its declaration case.  The value table is the fixed 32-entry one of
 * flow/values.c.  Everything is bounded and fails closed: at most eight preceding declarations or
 * pure local assignments are scanned, with a node budget; an effect, a write to a dependency, an
 * unknown form or a spent budget means "no reuse".  Only plain automatic integers whose address is
 * never taken take part.  -O1 and up.  Called by the shared walker and by arm64's emitter.
 */
module;

#include <array>
#include <stdint.h>
#include "common/attributes.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

struct EmSiblingState {
    EmValueTable table;
    uint32_t next, nodes;
    uint32_t target, match, symbol, symnode;
    const uint32_t *killed;
    uint32_t nkilled;
    bool check_killed;
    EmValueKey last_key, target_key;
};

static uint32_t em_sibling_value(cc::Unit *c, EmSiblingState *s, uint32_t n)
{
    const cc::Node *x = nullptr;
    EmValueKey key = {.operation = 0};
    uint32_t left = 0, right = 0, value = 0;
    const cc::Sym *sym = nullptr;
    if (!n || !s->nodes)
        return 0;
    --s->nodes;
    x = ast_node(c, n);
    if (!codegen_type_is_integer(c, x->ty) ||
        codegen_type_is_bitint(c, x->ty) ||
        (codegen_type_size(c, x->ty) != 4 && codegen_type_size(c, x->ty) != 8))
        return 0;
    if (x->op == cc::AstNodeKind::Variable) {
        if (s->check_killed)
            for (auto entry : common::vspan(s->killed, s->nkilled))
                if (entry == x->a)
                    return 0;
        sym = &c->syms[x->a];
        if (!codegen_symbol_is_local_variable(c, x->a) ||
            sym->kind != cc::AstSymbolKind::Variable ||
            sym->sc == cc::AstStorageClass::Static ||
            sym->sc == cc::AstStorageClass::Extern ||
            (sym->flags & cc::AstSymbolFlagAddressTaken) ||
            (cc::ast_type_qualifiers(sym->ty) & cc::AstQualifierVolatile) ||
            (ast_type(c, sym->ty)->flags & cc::AstTypeFlagAtomic) ||
            codegen_symbol_attributes(c, x->a)->asmname)
            return 0;
        if (s->target && x->a == s->symbol)
            s->symnode = n;
        return x->a + 1;
    }
    key.type = cc::ast_type_unqualified(x->ty);
    if (x->op == cc::AstNodeKind::Number) {
        key.operation = 1;
        key.immediate = static_cast<uint64_t>(
            codegen_integer_truncate(c, c->ipool[x->a], x->ty));
    } else if (x->op == cc::AstNodeKind::Cast &&
               (x->cast_kind() == cc::AstCastKind::Integer ||
                x->cast_kind() == cc::AstCastKind::Nop ||
                x->cast_kind() == cc::AstCastKind::Bool)) {
        left = em_sibling_value(c, s, x->a);
        if (!left)
            return 0;
        key.operation = UINT32_C(0x80000000) | x->aux;
        key.left = left;
    } else if (x->op == cc::AstNodeKind::Binary &&
               (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus ||
                x->aux == lex::LexTokenStar ||
                x->aux == lex::LexTokenAmpersand ||
                x->aux == lex::LexTokenPipe || x->aux == lex::LexTokenCaret)) {
        left = em_sibling_value(c, s, x->a);
        right = em_sibling_value(c, s, x->b);
        if (!left || !right)
            return 0;
        if (x->aux != lex::LexTokenMinus && left > right) {
            value = left;
            left = right;
            right = value;
        }
        key.operation = 2 + x->aux;
        key.left = left;
        key.right = right;
    } else
        return 0;
    s->last_key = key;
    value = em_values_lookup(&s->table, key);
    if (!s->table.active)
        return 0;
    /* Keep the initializer's identity available even if intervening expression
  * entries collide with it. Matching every field prevents false hits. */
    if (s->target && key.operation == s->target_key.operation &&
        key.type == s->target_key.type && key.left == s->target_key.left &&
        key.right == s->target_key.right &&
        key.immediate == s->target_key.immediate) {
        if (x->op == cc::AstNodeKind::Binary)
            s->match = n;
        return s->target;
    }
    if (value) {
        if (s->target && value == s->target && x->op == cc::AstNodeKind::Binary)
            s->match = n;
        return value;
    }
    if (!s->next || !em_values_insert(&s->table, key, s->next))
        return 0;
    return s->next++;
}

static VNOINLINE bool em_sibling_match(cc::Unit *c, uint32_t a, uint32_t b)
{
    EmSiblingState s{};
    uint32_t left = 0, right = 0;
    s.next = codegen_symbol_count(c) + 1;
    s.nodes = 32;
    em_values_reset(&s.table, 64);
    left = em_sibling_value(c, &s, a);
    right = em_sibling_value(c, &s, b);
    return left && left == right;
}

bool em_sibling_values(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n), *a = nullptr, *b = nullptr;
    if (!e->unit->options->opt || e->unit->cleanups_disabled ||
        x->op != cc::AstNodeKind::Binary ||
        (x->aux != lex::LexTokenPlus && x->aux != lex::LexTokenMinus &&
         x->aux != lex::LexTokenStar && x->aux != lex::LexTokenAmpersand &&
         x->aux != lex::LexTokenPipe && x->aux != lex::LexTokenCaret))
        return false;
    a = ast_node(c, x->a);
    b = ast_node(c, x->b);
    if (a->op != cc::AstNodeKind::Binary || b->op != cc::AstNodeKind::Binary ||
        cc::ast_type_unqualified(a->ty) != cc::ast_type_unqualified(x->ty) ||
        cc::ast_type_unqualified(b->ty) != cc::ast_type_unqualified(x->ty) ||
        codegen_symbol_count(c) >= UINT32_MAX - 32)
        return false;
    return em_sibling_match(c, x->a, x->b);
}

/* Reuse an ordinary initialized local in a later pure expression. The
 * consumer must already reference that local, so unused-init elimination
 * cannot remove its definition. The value-numbering scan fails closed. */
static VNOINLINE bool em_decl_reuse_match(cc::Unit *c, uint32_t init,
                                          uint32_t ret, uint32_t symbol,
                                          const uint32_t *killed,
                                          uint32_t nkilled, uint32_t *from,
                                          uint32_t *to)
{
    EmSiblingState s{};
    uint32_t result = 0;
    s.next = codegen_symbol_count(c) + 1;
    s.nodes = 32;
    s.symbol = symbol;
    s.killed = killed;
    s.nkilled = nkilled;
    s.check_killed = true;
    em_values_reset(&s.table, 64);
    s.target = em_sibling_value(c, &s, init);
    if (!s.target)
        return false;
    s.target_key = s.last_key;
    s.check_killed = false;
    result = em_sibling_value(c, &s, ret);
    if (!result || !s.match || !s.symnode)
        return false;
    *from = s.match;
    *to = s.symnode;
    return true;
}

bool em_decl_reuse_values(CodegenContext *e, uint32_t decl, uint32_t consumer,
                          const uint32_t *killed, uint32_t nkilled,
                          uint32_t *from, uint32_t *to)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *d = nullptr, *r = nullptr;
    const cc::Sym *s = nullptr;
    uint32_t expr = 0;
    if (!e->unit->options->opt || e->unit->cleanups_disabled || !decl ||
        !consumer)
        return false;
    d = ast_node(c, decl);
    r = ast_node(c, consumer);
    if (d->op != cc::AstNodeKind::Declaration || !d->b ||
        ast_node(c, d->b)->op != cc::AstNodeKind::Binary ||
        codegen_symbol_count(c) >= UINT32_MAX - 32)
        return false;
    s = &c->syms[d->a];
    for (auto entry : common::vspan(killed, nkilled))
        if (entry == d->a)
            return false;
    if (!codegen_symbol_is_local_variable(c, d->a) ||
        s->kind != cc::AstSymbolKind::Variable ||
        s->sc == cc::AstStorageClass::Static ||
        s->sc == cc::AstStorageClass::Extern ||
        (s->flags & cc::AstSymbolFlagAddressTaken) ||
        (cc::ast_type_qualifiers(s->ty) & cc::AstQualifierVolatile) ||
        (ast_type(c, s->ty)->flags & cc::AstTypeFlagAtomic) ||
        codegen_symbol_attributes(c, d->a)->cleanup ||
        codegen_symbol_attributes(c, d->a)->asmname ||
        cc::ast_type_unqualified(s->ty) !=
            cc::ast_type_unqualified(ast_node(c, d->b)->ty))
        return false;
    if (r->op == cc::AstNodeKind::Return) {
        expr = r->a;
    } else if (r->op == cc::AstNodeKind::Declaration && r->a != d->a) {
        const cc::Sym *out = &c->syms[r->a];
        if (!codegen_symbol_is_local_variable(c, r->a) ||
            out->kind != cc::AstSymbolKind::Variable ||
            out->sc == cc::AstStorageClass::Static ||
            out->sc == cc::AstStorageClass::Extern ||
            (out->flags & cc::AstSymbolFlagAddressTaken) ||
            (cc::ast_type_qualifiers(out->ty) & cc::AstQualifierVolatile) ||
            (ast_type(c, out->ty)->flags & cc::AstTypeFlagAtomic) ||
            codegen_symbol_attributes(c, r->a)->cleanup ||
            codegen_symbol_attributes(c, r->a)->asmname || !r->b ||
            cc::ast_type_unqualified(out->ty) !=
                cc::ast_type_unqualified(ast_node(c, r->b)->ty))
            return false;
        expr = r->b;
    } else if (r->op == cc::AstNodeKind::Expression && r->a) {
        const cc::Node *assign = ast_node(c, r->a), *lhs = nullptr;
        const cc::Sym *out = nullptr;
        if (assign->op != cc::AstNodeKind::Assign || !assign->a || !assign->b ||
            (assign->aux && assign->aux != lex::LexTokenPlus &&
             assign->aux != lex::LexTokenMinus &&
             assign->aux != lex::LexTokenStar &&
             assign->aux != lex::LexTokenAmpersand &&
             assign->aux != lex::LexTokenPipe &&
             assign->aux != lex::LexTokenCaret))
            return false;
        lhs = ast_node(c, assign->a);
        if (lhs->op != cc::AstNodeKind::Variable)
            return false;
        out = &c->syms[lhs->a];
        if (!codegen_symbol_is_local_variable(c, lhs->a) ||
            out->kind != cc::AstSymbolKind::Variable ||
            out->sc == cc::AstStorageClass::Static ||
            out->sc == cc::AstStorageClass::Extern ||
            (out->flags & cc::AstSymbolFlagAddressTaken) ||
            (cc::ast_type_qualifiers(out->ty) & cc::AstQualifierVolatile) ||
            (ast_type(c, out->ty)->flags & cc::AstTypeFlagAtomic) ||
            codegen_symbol_attributes(c, lhs->a)->asmname ||
            cc::ast_type_unqualified(out->ty) !=
                cc::ast_type_unqualified(ast_node(c, assign->b)->ty))
            return false;
        expr = assign->b;
    } else
        return false;
    if (!expr || ast_node(c, expr)->op != cc::AstNodeKind::Binary)
        return false;
    /* Common two-variable expressions need no table when an operand was written. */
    if (nkilled) {
        const cc::Node *init = ast_node(c, d->b), *a = ast_node(c, init->a),
                       *b = ast_node(c, init->b);
        for (auto entry : common::vspan(killed, nkilled))
            if ((a->op == cc::AstNodeKind::Variable && a->a == entry) ||
                (b->op == cc::AstNodeKind::Variable && b->a == entry))
                return false;
    }
    return em_decl_reuse_match(c, d->b, expr, d->a, killed, nkilled, from, to);
}

/* A declaration of a new, nonobservable scalar with a pure initializer cannot
 * change an earlier local value. Used only while scanning a short block suffix. */
static VNOINLINE bool em_value_pure_decl(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *d = ast_node(c, n);
    const cc::Sym *y = nullptr;
    EmSiblingState s{};
    if (d->op != cc::AstNodeKind::Declaration)
        return false;
    y = &c->syms[d->a];
    if (!codegen_symbol_is_local_variable(c, d->a) ||
        y->kind != cc::AstSymbolKind::Variable ||
        y->sc == cc::AstStorageClass::Static ||
        y->sc == cc::AstStorageClass::Extern ||
        (y->flags & cc::AstSymbolFlagAddressTaken) ||
        (cc::ast_type_qualifiers(y->ty) & cc::AstQualifierVolatile) ||
        (ast_type(c, y->ty)->flags & cc::AstTypeFlagAtomic) ||
        codegen_symbol_attributes(c, d->a)->cleanup ||
        codegen_symbol_attributes(c, d->a)->asmname ||
        !codegen_type_is_integer(c, y->ty) ||
        codegen_type_is_bitint(c, y->ty) ||
        (codegen_type_size(c, y->ty) != 4 && codegen_type_size(c, y->ty) != 8))
        return false;
    if (!d->b)
        return true;
    if (cc::ast_type_unqualified(y->ty) !=
            cc::ast_type_unqualified(ast_node(c, d->b)->ty) ||
        codegen_symbol_count(c) >= UINT32_MAX - 32)
        return false;
    s.next = codegen_symbol_count(c) + 1;
    s.nodes = 32;
    em_values_reset(&s.table, 64);
    return em_sibling_value(c, &s, d->b) != 0;
}

/* Cheap preflight: identify a possible ordinary local write without walking
 * its RHS. The RHS is proved only if a later candidate survives invalidation. */
static bool em_value_local_write(CodegenContext *e, uint32_t n,
                                 uint32_t *written)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *stmt = ast_node(c, n), *a = nullptr, *lhs = nullptr;
    const cc::Sym *y = nullptr;
    bool increment = false;
    if (stmt->op != cc::AstNodeKind::Expression || !stmt->a)
        return false;
    a = ast_node(c, stmt->a);
    increment = a->op == cc::AstNodeKind::PreIncrement ||
                a->op == cc::AstNodeKind::PreDecrement ||
                a->op == cc::AstNodeKind::PostIncrement ||
                a->op == cc::AstNodeKind::PostDecrement;
    if (!increment &&
        (a->op != cc::AstNodeKind::Assign || !a->b ||
         (a->aux && a->aux != lex::LexTokenPlus &&
          a->aux != lex::LexTokenMinus && a->aux != lex::LexTokenStar &&
          a->aux != lex::LexTokenAmpersand && a->aux != lex::LexTokenPipe &&
          a->aux != lex::LexTokenCaret)))
        return false;
    if (!a->a)
        return false;
    lhs = ast_node(c, a->a);
    if (lhs->op != cc::AstNodeKind::Variable)
        return false;
    y = &c->syms[lhs->a];
    if (!codegen_symbol_is_local_variable(c, lhs->a) ||
        y->kind != cc::AstSymbolKind::Variable ||
        y->sc == cc::AstStorageClass::Static ||
        y->sc == cc::AstStorageClass::Extern ||
        (y->flags & cc::AstSymbolFlagAddressTaken) ||
        (cc::ast_type_qualifiers(y->ty) & cc::AstQualifierVolatile) ||
        (ast_type(c, y->ty)->flags & cc::AstTypeFlagAtomic) ||
        codegen_symbol_attributes(c, lhs->a)->asmname ||
        !codegen_type_is_integer(c, y->ty) ||
        codegen_type_is_bitint(c, y->ty) ||
        (codegen_type_size(c, y->ty) != 4 &&
         codegen_type_size(c, y->ty) != 8) ||
        codegen_symbol_count(c) >= UINT32_MAX - 32 ||
        (!increment && cc::ast_type_unqualified(y->ty) !=
                           cc::ast_type_unqualified(ast_node(c, a->b)->ty)))
        return false;
    *written = lhs->a;
    return true;
}

/* Only a surviving candidate pays for the bounded purity proof. */
static VNOINLINE bool em_value_local_assignment(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *a = ast_node(c, ast_node(c, n)->a);
    EmSiblingState s{};
    if (a->op != cc::AstNodeKind::Assign)
        return true; /* preflight accepted an increment */
    s.next = codegen_symbol_count(c) + 1;
    s.nodes = 32;
    em_values_reset(&s.table, 64);
    return em_sibling_value(c, &s, a->b) != 0;
}

/* Scan at most eight preceding declarations or pure local assignments.
 * A written dependency invalidates a candidate; all other effects stop. */
bool em_block_value_reuse(CodegenContext *e, const cc::Node *block,
                          uint32_t first, uint32_t i, uint32_t *from,
                          uint32_t *to)
{
    cc::Unit *c = e->compile_context;
    uint32_t consumer = 0;
    uint32_t count = 0;
    std::array<uint32_t, 8> killed;
    std::array<uint32_t, 8> writes;
    uint32_t nkilled = 0;
    if (!e->unit->options->opt || e->unit->cleanups_disabled || i <= first)
        return false;
    consumer = c->lists[block->b + i];
    if (ast_node(c, consumer)->op == cc::AstNodeKind::Expression) {
        const cc::Node *stmt = ast_node(c, consumer), *assign = nullptr,
                       *rhs = nullptr;
        if (!stmt->a || ast_node(c, stmt->a)->op != cc::AstNodeKind::Assign)
            return false;
        assign = ast_node(c, stmt->a);
        if (!assign->b || ast_node(c, assign->b)->op != cc::AstNodeKind::Binary)
            return false;
        rhs = ast_node(c, assign->b);
        if (ast_node(c, rhs->a)->op != cc::AstNodeKind::Binary &&
            ast_node(c, rhs->b)->op != cc::AstNodeKind::Binary)
            return false;
    } else if (ast_node(c, consumer)->op != cc::AstNodeKind::Return &&
               ast_node(c, consumer)->op != cc::AstNodeKind::Declaration)
        return false;
    while (i > first && count++ < 8) {
        uint32_t prev = c->lists[block->b + --i];
        if (ast_node(c, prev)->op == cc::AstNodeKind::Expression) {
            uint32_t written = 0;
            if (!em_value_local_write(e, prev, &written))
                break;
            writes[nkilled] = prev;
            killed[nkilled++] = written;
            continue;
        }
        if (ast_node(c, prev)->op != cc::AstNodeKind::Declaration)
            break;
        if (em_decl_reuse_values(e, prev, consumer, killed.data(), nkilled,
                                 from, to)) {
            for (auto entry : common::vspan(writes.data(), nkilled))
                if (!em_value_local_assignment(e, entry))
                    return false;
            return true;
        }
        if (!em_value_pure_decl(e, prev))
            break;
    }
    return false;
}
} // namespace codegen

} // extern "C++"
