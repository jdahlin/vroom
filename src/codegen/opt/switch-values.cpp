/*
 * switch-values.c: turn a switch whose cases only produce integer constants (`case 1: return 5;`,
 * `case 2: x = 7; break;`) into a table lookup, when the table is small and the proof is complete.
 *
 * em_switch_values_plan examines the one switch being emitted, with a budget of 64 cases, and fills a
 * recipe or says no; nothing in the AST is rewritten and no IR is built.  A plan that is accepted is
 * queued per function (em_switch_values_queue) and the table is written after the function, inside
 * its chunk (em_switch_values_emit, called by the backends after end_function); a retried function
 * discards the queue (em_switch_values_reset) so regeneration does not duplicate tables.  Used through
 * adapters in walk/switch-values.c and arm64.
 */
#include <array>
#include "common/bytes.h"
#include "common/literal.h"
#include "../codegen-internal.h"
#include "common/span.h"
namespace codegen
{

struct Svproof {
    cc::Unit *c;
    unsigned budget, n, first;
    EmSwitchCase cases[64];
    std::array<uint64_t, 64> value;
    bool pending_default, default_seen, have_default, mode_set, is_return,
        assigned;
    uint64_t fallback, pending_value;
    uint32_t destination;
    cc::AstQualifiedType ty;
};

static bool sv_integer(cc::Unit *c, cc::AstQualifiedType t)
{
    uint64_t z = codegen_type_size(c, t);
    return codegen_type_is_integer(c, t) && !codegen_type_is_bitint(c, t) &&
           !codegen_type_is_bitint_big(c, t) &&
           !(ast_type(c, t)->flags & cc::AstTypeFlagAtomic) &&
           (z == 1 || z == 2 || z == 4 || z == 8);
}

/* cc_eval is called only after this small pure integer expression proof. */
static bool sv_constant(Svproof *p, uint32_t n, uint64_t *v)
{
    cc::Unit *c = p->c;
    if (!n || !p->budget--)
        return false;
    const cc::Node *x = ast_node(c, n);
    if (!sv_integer(c, x->ty))
        return false;
    uint64_t unused = 0;
    switch (x->op) {
    case cc::AstNodeNumber:
        break;
    case cc::AstNodeCast:
        if (x->aux != cc::AstCastInteger && x->aux != cc::AstCastNop &&
            x->aux != cc::AstCastBool)
            return false;
        if (!sv_constant(p, x->a, &unused))
            return false;
        break;
    case cc::AstNodeUnary:
        if (!sv_constant(p, x->a, &unused))
            return false;
        break;
    case cc::AstNodeBinary:
        if (!sv_constant(p, x->a, &unused) || !sv_constant(p, x->b, &unused))
            return false;
        break;
    default:
        return false;
    }
    cc::Value cv{};
    if (!cc::eval(c, n, &cv) || cv.kind != cc::CcValueInteger)
        return false;
    *v = static_cast<uint64_t>(codegen_integer_truncate(c, cv.i, x->ty));
    return true;
}

static bool sv_terminal(Svproof *p, uint32_t n, unsigned depth)
{
    cc::Unit *c = p->c;
    if (!n || !p->budget-- || depth > 4)
        return false;
    const cc::Node *x = ast_node(c, n);
    if (x->op == cc::AstNodeBlock) {
        for (uint32_t i = 0; i < x->c; i++)
            if (!sv_terminal(p, c->lists[x->b + i], depth + 1))
                return false;
        return true;
    }
    bool ret = x->op == cc::AstNodeReturn;
    if (ret || (x->op == cc::AstNodeExpression && x->a &&
                ast_node(c, x->a)->op == cc::AstNodeAssign)) {
        if ((p->first == p->n && !p->pending_default) || p->assigned)
            return false;
        uint32_t expr = x->a, destination = 0;
        cc::AstQualifiedType ty = 0;
        if (!ret) {
            const cc::Node *a = ast_node(c, expr), *lhs = ast_node(c, a->a);
            if (a->aux || lhs->op != cc::AstNodeVariable)
                return false;
            const cc::Sym *s = &c->syms[lhs->a];
            ty = lhs->ty;
            if (s->kind != cc::AstSymbolVariable || !s->depth ||
                s->sc == cc::AstStorageStatic ||
                s->sc == cc::AstStorageExtern ||
                (AST_QUALIFIED_TYPE_QUALIFIERS(ty) &
                 cc::AstQualifierVolatile) ||
                codegen_symbol_attributes(c, lhs->a)->cleanup)
                return false;
            destination = a->a;
            expr = a->b;
        } else {
            if (!expr)
                return false;
            ty = ast_node(c, expr)->ty;
        }
        if (!sv_integer(c, ty))
            return false;
        if (p->mode_set && (p->is_return != ret ||
                            AST_QUALIFIED_TYPE_UNQUALIFIED(p->ty) !=
                                AST_QUALIFIED_TYPE_UNQUALIFIED(ty) ||
                            (!ret && ast_node(c, p->destination)->a !=
                                         ast_node(c, destination)->a)))
            return false;
        uint64_t value = 0;
        if (!sv_constant(p, expr, &value))
            return false;
        p->mode_set = true;
        p->is_return = ret;
        p->ty = ty;
        if (destination)
            p->destination = destination;
        if (!ret) {
            p->assigned = true;
            p->pending_value = value;
            return true;
        }
        p->pending_value = value;
    } else if (x->op == cc::AstNodeBreak) {
        if (!p->assigned)
            return false;
        p->assigned = false;
    } else
        return false;
    for (unsigned i = p->first; i < p->n; i++)
        p->value[i] = p->pending_value;
    p->first = p->n;
    if (p->pending_default) {
        p->fallback = p->pending_value;
        p->have_default = true;
        p->pending_default = false;
    }
    return true;
}

VPRIV bool em_switch_values_plan(cc::Unit *c, uint32_t n,
                                 EmSwitchValuesRecipe *r)
{
    if (n > 0x0fffffffu || ast_node(c, n)->op != cc::AstNodeSwitch)
        return false;
    const cc::Node *sw = ast_node(c, n), *body = ast_node(c, sw->b);
    cc::AstQualifiedType ct = ast_node(c, sw->a)->ty;
    unsigned bits = static_cast<unsigned>(codegen_type_size(c, ct)) * 8;
    if (body->op != cc::AstNodeBlock || body->c < 7 || body->c > 128 ||
        !sv_integer(c, ct) || (bits != 32 && bits != 64))
        return false;
    Svproof p = {.c = c, .budget = 128};
    for (uint32_t i = 0; i < body->c; i++) {
        uint32_t s = c->lists[body->b + i];
        while (s && (ast_node(c, s)->op == cc::AstNodeCase ||
                     ast_node(c, s)->op == cc::AstNodeDefault)) {
            if (!p.budget-- || p.assigned)
                return false;
            const cc::Node *x = ast_node(c, s);
            if (x->op == cc::AstNodeDefault) {
                if (p.default_seen)
                    return false;
                p.default_seen = p.pending_default = true;
            } else {
                if (p.n == 64)
                    return false;
                p.cases[p.n++] = VCC_LITERAL(EmSwitchCase, c->ipool[x->a],
                                             c->ipool[x->b], 0);
            }
            s = x->c;
        }
        if (s && !sv_terminal(&p, s, 0))
            return false;
    }
    if (!p.have_default || p.assigned || p.pending_default || p.first != p.n ||
        p.n < 4)
        return false;
    /* Sort copied intervals, retaining each result through the target field. */
    for (unsigned i = 0; i < p.n; i++)
        p.cases[i].target = i;
    if (!em_switch_prepare(p.cases, p.n, bits, codegen_type_is_signed(c, ct)))
        return false;
    I128 lo = p.cases[0].lo, hi = p.cases[p.n - 1].hi;
    U128 span = static_cast<U128>(hi) - static_cast<U128>(lo);
    if (span >= 256)
        return false;
    unsigned slots = static_cast<unsigned>(span) + 1, covered = 0, distinct = 1;
    std::array<uint64_t, 65> seen = {p.fallback};
    for (const auto &entry : common::vspan(p.cases, p.n)) {
        covered += static_cast<unsigned>(static_cast<U128>(entry.hi) -
                                         static_cast<U128>(entry.lo)) +
                   1;
        uint64_t v = p.value[entry.target];
        unsigned j = 0;
        while (j < distinct && seen[j] != v)
            j++;
        if (j == distinct)
            seen[distinct++] = v;
    }
    if (covered < 6 || covered * 2 < slots || distinct < 3)
        return false;
    /* A literal selector already has a cheaper existing selected-case path. */
    if (ast_node(c, sw->a)->op == cc::AstNodeNumber)
        return false;
    *r = VCC_LITERAL(EmSwitchValuesRecipe, .lo = lo, .fallback = p.fallback,
                     .ty = p.ty, .destination = p.destination,
                     .slots = (uint16_t)slots, .selector_bits = (uint8_t)bits,
                     .element_bytes = (uint8_t)codegen_type_size(c, p.ty),
                     .is_return = p.is_return);
    for (auto &value : common::vspan(r->values, slots))
        value = p.fallback;
    for (const auto &entry : common::vspan(p.cases, p.n)) {
        auto a = static_cast<unsigned>(static_cast<U128>(entry.lo) -
                                       static_cast<U128>(lo));
        auto b = static_cast<unsigned>(static_cast<U128>(entry.hi) -
                                       static_cast<U128>(lo));
        for (; a <= b; a++)
            r->values[a] = p.value[entry.target];
    }
    return true;
}

struct EmSwitchValuesData {
    EmSwitchValuesData *next;
    uint32_t node;
    uint16_t slots;
    uint8_t bytes;
};

static inline unsigned char *switch_value_bytes(EmSwitchValuesData *p)
{
    return reinterpret_cast<unsigned char *>(p + 1);
}

VPRIV bool em_switch_values_queue(CodegenContext *e, uint32_t n,
                                  const EmSwitchValuesRecipe *r)
{
    size_t len = static_cast<size_t>(r->slots) * r->element_bytes;
    auto *t = static_cast<EmSwitchValuesData *>(
        malloc(sizeof(EmSwitchValuesData) + len));
    if (!t)
        return false;
    t->node = n;
    t->slots = r->slots;
    t->bytes = r->element_bytes;
    t->next = nullptr;
    for (unsigned i = 0; i < r->slots; i++)
        common::bytes_store(switch_value_bytes(t) + i * r->element_bytes,
                            r->values[i], static_cast<int>(r->element_bytes));
    EmSwitchValuesData **tail = &e->switch_values;
    while (*tail)
        tail = &(*tail)->next;
    *tail = t;
    return true;
}

VPRIV void em_switch_values_reset(CodegenContext *e)
{
    while (e->switch_values) {
        EmSwitchValuesData *t = e->switch_values;
        e->switch_values = t->next;
        free(t);
    }
}

/* Called after function size/CFI/end_function, inside its existing chunk.
 * Retries discard the per-function queue before regeneration. */
VPRIV void em_switch_values_emit(CodegenContext *e)
{
    for (EmSwitchValuesData *t = e->switch_values; t; t = t->next) {
        uint32_t ref = reference_make(CodegenReferenceTable, t->node);
        unsigned p2 = 0;
        if (t->bytes == 8) {
            p2 = 3;
        } else if (t->bytes == 4) {
            p2 = 2;
        } else if (t->bytes == 2) {
            p2 = 1;
        } else {
            p2 = 0;
        }
        size_t len = static_cast<size_t>(t->slots) * t->bytes,
               h = codegen_item_open(e, CodegenItemText);
        if (target_is_wasm(e->compile_context))
            common::buffer_format_append(
                &e->out, "\t.section\t.rodata..Lswitch.values.%u,\"\",@\n",
                reference_index(ref));
        else
            common::vtext_string_append(
                &e->out, target_is_win64(e->compile_context)
                             ? "\t.section\t.rdata,\"dr\"\n"
                             : "\t.section\t.rodata,\"a\",@progbits\n");
        common::buffer_format_append(&e->out, "\t.p2align\t%u\n", p2);
        codegen_item_close(e, h);
        if (codegen_context_is_direct(e)) {
            h = codegen_item_open(e, CodegenItemLabel);
            memcpy(codegen_item_room_need(e, 4), &ref, 4);
            codegen_item_close(e, h);
            h = codegen_item_open(e, CodegenItemBytes);
            memcpy(codegen_item_room_need(e, len), switch_value_bytes(t), len);
            codegen_item_close(e, h);
        } else {
            codegen_reference_name_append(e->compile_context, &e->out, ref);
            common::vtext_string_append(&e->out, ":\n");
            for (size_t i = 0; i < len; i++) {
                common::vtext_string_append(&e->out, "\t.byte\t");
                common::vtext_unsigned_append(&e->out,
                                              switch_value_bytes(t)[i]);
                common::vtext_char_append(&e->out, '\n');
            }
            if (target_is_wasm(e->compile_context)) {
                common::vtext_string_append(&e->out, "\t.size\t");
                codegen_reference_name_append(e->compile_context, &e->out, ref);
                common::buffer_format_append(&e->out, ", %zu\n", len);
            }
        }
    }
    em_switch_values_reset(e);
}
} // namespace codegen
