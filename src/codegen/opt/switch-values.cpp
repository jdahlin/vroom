/*
 * switch-values.c: turn a switch whose cases only produce integer constants (`case 1: return 5;`,
 * `case 2: x = 7; break;`) into a table lookup, when the table is small and the proof is complete.
 *
 * em_switch_values_plan examines the one switch being emitted, with a budget of 64 cases, and fills a
 * recipe or says no; nothing in the AST is rewritten and no IR is built.  A plan that is accepted is
 * queued per function (em_switch_values_queue) and the table is written after the function, inside
 * its chunk (em_switch_values_emit, called by the backends after end_function); a retried function
 * discards the queue (em_switch_values_reset) so regeneration does not duplicate tables.  Used through
 * adapters in walk/switch-values.c, arm64 and wasm.
 */
#include <array>
#include "common/literal.h"
#include "../codegen-internal.h"
#include "common/span.h"

struct svproof {
    cc::Context *c;
    unsigned budget, n, first;
    em_switch_case cases[64];
    std::array<uint64_t, 64> value;
    bool pending_default, default_seen, have_default, mode_set, is_return,
        assigned;
    uint64_t fallback, pending_value;
    uint32_t destination;
    cc::ast_qualified_type ty;
};

static bool sv_integer(cc::Context *c, cc::ast_qualified_type t)
{
    uint64_t z = codegen_type_size(c, t);
    return codegen_type_is_integer(c, t) && !codegen_type_is_bitint(c, t) &&
           !codegen_type_is_bitint_big(c, t) &&
           !(T(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
           (z == 1 || z == 2 || z == 4 || z == 8);
}

/* cc_eval is called only after this small pure integer expression proof. */
static bool sv_constant(svproof *p, uint32_t n, uint64_t *v)
{
    cc::Context *c = p->c;
    if (!n || !p->budget--)
        return false;
    const cc::node *x = N(n);
    if (!sv_integer(c, x->ty))
        return false;
    uint64_t unused;
    switch (x->op) {
    case cc::AST_NODE_NUMBER:
        break;
    case cc::AST_NODE_CAST:
        if (x->aux != cc::AST_CAST_INTEGER && x->aux != cc::AST_CAST_NOP &&
            x->aux != cc::AST_CAST_BOOL)
            return false;
        if (!sv_constant(p, x->a, &unused))
            return false;
        break;
    case cc::AST_NODE_UNARY:
        if (!sv_constant(p, x->a, &unused))
            return false;
        break;
    case cc::AST_NODE_BINARY:
        if (!sv_constant(p, x->a, &unused) || !sv_constant(p, x->b, &unused))
            return false;
        break;
    default:
        return false;
    }
    cc::Value cv;
    if (!cc::eval(c, n, &cv) || cv.kind != cc::CC_VALUE_INTEGER)
        return false;
    *v = static_cast<uint64_t>(codegen_integer_truncate(c, cv.i, x->ty));
    return true;
}

static bool sv_terminal(svproof *p, uint32_t n, unsigned depth)
{
    cc::Context *c = p->c;
    if (!n || !p->budget-- || depth > 4)
        return false;
    const cc::node *x = N(n);
    if (x->op == cc::AST_NODE_BLOCK) {
        for (uint32_t i = 0; i < x->c; i++)
            if (!sv_terminal(p, c->lists[x->b + i], depth + 1))
                return false;
        return true;
    }
    bool ret = x->op == cc::AST_NODE_RETURN;
    if (ret || (x->op == cc::AST_NODE_EXPRESSION && x->a &&
                N(x->a)->op == cc::AST_NODE_ASSIGN)) {
        if ((p->first == p->n && !p->pending_default) || p->assigned)
            return false;
        uint32_t expr = x->a, destination = 0;
        cc::ast_qualified_type ty;
        if (!ret) {
            const cc::node *a = N(expr), *lhs = N(a->a);
            if (a->aux || lhs->op != cc::AST_NODE_VARIABLE)
                return false;
            const cc::sym *s = &c->syms[lhs->a];
            ty = lhs->ty;
            if (s->kind != cc::AST_SYMBOL_VARIABLE || !s->depth ||
                s->sc == cc::AST_STORAGE_STATIC ||
                s->sc == cc::AST_STORAGE_EXTERN ||
                (AST_QUALIFIED_TYPE_QUALIFIERS(ty) &
                 cc::AST_QUALIFIER_VOLATILE) ||
                codegen_symbol_attributes(c, lhs->a)->cleanup)
                return false;
            destination = a->a;
            expr = a->b;
        } else {
            if (!expr)
                return false;
            ty = N(expr)->ty;
        }
        if (!sv_integer(c, ty))
            return false;
        if (p->mode_set &&
            (p->is_return != ret ||
             AST_QUALIFIED_TYPE_UNQUALIFIED(p->ty) !=
                 AST_QUALIFIED_TYPE_UNQUALIFIED(ty) ||
             (!ret && N(p->destination)->a != N(destination)->a)))
            return false;
        uint64_t value;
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
    } else if (x->op == cc::AST_NODE_BREAK) {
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

VPRIV bool em_switch_values_plan(cc::Context *c, uint32_t n,
                                 em_switch_values_recipe *r)
{
    if (n > 0x0fffffffu || N(n)->op != cc::AST_NODE_SWITCH)
        return false;
    const cc::node *sw = N(n), *body = N(sw->b);
    cc::ast_qualified_type ct = N(sw->a)->ty;
    unsigned bits = static_cast<unsigned>(codegen_type_size(c, ct)) * 8;
    if (body->op != cc::AST_NODE_BLOCK || body->c < 7 || body->c > 128 ||
        !sv_integer(c, ct) || (bits != 32 && bits != 64))
        return false;
    svproof p = {.c = c, .budget = 128};
    for (uint32_t i = 0; i < body->c; i++) {
        uint32_t s = c->lists[body->b + i];
        while (s && (N(s)->op == cc::AST_NODE_CASE ||
                     N(s)->op == cc::AST_NODE_DEFAULT)) {
            if (!p.budget-- || p.assigned)
                return false;
            const cc::node *x = N(s);
            if (x->op == cc::AST_NODE_DEFAULT) {
                if (p.default_seen)
                    return false;
                p.default_seen = p.pending_default = true;
            } else {
                if (p.n == 64)
                    return false;
                p.cases[p.n++] = VCC_LITERAL(em_switch_case, c->ipool[x->a],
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
    i128 lo = p.cases[0].lo, hi = p.cases[p.n - 1].hi;
    u128 span = static_cast<u128>(hi) - static_cast<u128>(lo);
    if (span >= 256)
        return false;
    unsigned slots = static_cast<unsigned>(span) + 1, covered = 0, distinct = 1;
    std::array<uint64_t, 65> seen = {p.fallback};
    for (const auto &entry : common::vspan(p.cases, p.n)) {
        covered += static_cast<unsigned>(static_cast<u128>(entry.hi) -
                                         static_cast<u128>(entry.lo)) +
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
    if (N(sw->a)->op == cc::AST_NODE_NUMBER)
        return false;
    *r = VCC_LITERAL(em_switch_values_recipe, .lo = lo, .fallback = p.fallback,
                     .ty = p.ty, .destination = p.destination,
                     .slots = (uint16_t)slots, .selector_bits = (uint8_t)bits,
                     .element_bytes = (uint8_t)codegen_type_size(c, p.ty),
                     .is_return = p.is_return);
    for (auto &value : common::vspan(r->values, slots))
        value = p.fallback;
    for (const auto &entry : common::vspan(p.cases, p.n)) {
        auto a = static_cast<unsigned>(static_cast<u128>(entry.lo) -
                                       static_cast<u128>(lo));
        auto b = static_cast<unsigned>(static_cast<u128>(entry.hi) -
                                       static_cast<u128>(lo));
        for (; a <= b; a++)
            r->values[a] = p.value[entry.target];
    }
    return true;
}

struct em_switch_values_data {
    em_switch_values_data *next;
    uint32_t node;
    uint16_t slots;
    uint8_t bytes;
};

static inline unsigned char *switch_value_bytes(em_switch_values_data *p)
{
    return reinterpret_cast<unsigned char *>(p + 1);
}

VPRIV bool em_switch_values_queue(codegen_context *e, uint32_t n,
                                  const em_switch_values_recipe *r)
{
    size_t len = static_cast<size_t>(r->slots) * r->element_bytes;
    auto *t = static_cast<em_switch_values_data *>(
        malloc(sizeof(em_switch_values_data) + len));
    if (!t)
        return false;
    t->node = n;
    t->slots = r->slots;
    t->bytes = r->element_bytes;
    t->next = nullptr;
    for (unsigned i = 0; i < r->slots; i++)
        for (unsigned b = 0; b < r->element_bytes; b++)
            switch_value_bytes(t)[i * r->element_bytes + b] =
                static_cast<unsigned char>(r->values[i] >> (8 * b));
    em_switch_values_data **tail = &e->switch_values;
    while (*tail)
        tail = &(*tail)->next;
    *tail = t;
    return true;
}

VPRIV void em_switch_values_reset(codegen_context *e)
{
    while (e->switch_values) {
        em_switch_values_data *t = e->switch_values;
        e->switch_values = t->next;
        free(t);
    }
}

/* Called after function size/CFI/end_function, inside its existing chunk.
 * Retries discard the per-function queue before regeneration. */
VPRIV void em_switch_values_emit(codegen_context *e)
{
    for (em_switch_values_data *t = e->switch_values; t; t = t->next) {
        uint32_t ref = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_TABLE, t->node);
        unsigned p2;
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
               h = codegen_item_open(e, CODEGEN_ITEM_TEXT);
        if (WASM(e->compile_context)) {
            common::vtext_string_append(&e->out, "\t.section\t.rodata.");
            codegen_reference_name_append(e->compile_context, &e->out, ref);
            common::vtext_string_append(&e->out, ",\"\",@\n");
        } else
            common::vtext_string_append(
                &e->out, CODEGEN_IS_WIN64(e->compile_context)
                             ? "\t.section\t.rdata,\"dr\"\n"
                             : "\t.section\t.rodata,\"a\",@progbits\n");
        common::vtext_format_append(&e->out, "\t.p2align\t%u\n", p2);
        codegen_item_close(e, h);
        if (codegen_context_is_direct(e)) {
            h = codegen_item_open(e, CODEGEN_ITEM_LABEL);
            memcpy(codegen_item_room_need(e, 4), &ref, 4);
            codegen_item_close(e, h);
            h = codegen_item_open(e, CODEGEN_ITEM_BYTES);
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
            if (WASM(e->compile_context)) {
                common::vtext_string_append(&e->out, "\t.size\t");
                codegen_reference_name_append(e->compile_context, &e->out, ref);
                common::vtext_format_append(
                    &e->out, ", %llu\n", static_cast<unsigned long long>(len));
            }
        }
    }
    em_switch_values_reset(e);
}
