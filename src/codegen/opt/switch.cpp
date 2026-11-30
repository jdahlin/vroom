/*
 * switch.c: how a switch is dispatched, the same for every target: a table, a binary tree or a
 * linear chain (em_switch_strategy), and sorting and checking the cases (em_switch_prepare).
 *
 * A jump table needs at least 4 cases, no ranges, a target that has tables, and a span under
 * 4 * cases + 8 and under 65536 entries; 8 or more cases otherwise get a tree.  Comparisons are in
 * 128 bits so that extreme 64-bit case values cannot overflow.  No allocation and no AST walk.
 * Called by the shared walker (walk/statement.c) and by arm64's and wasm's statement lowering.
 */
#include "../codegen-internal.h"
#include "common/span.h"

VPRIV int em_switch_strategy(uint32_t n, i128 lo, i128 hi, bool ranges,
                             bool tables)
{
    /* Compare in unsigned 128 bits: even extreme signed/unsigned 64-bit
	 * endpoints cannot overflow. A table remains bounded to 65536 entries. */
    u128 span = static_cast<u128>(hi) - static_cast<u128>(lo);
    if (tables && n >= 4 && !ranges && hi >= lo &&
        span < static_cast<u128>(4) * n + 8 && span < 65536)
        return EM_SWITCH_TABLE;
    if (n >= 8) {
        return EM_SWITCH_TREE;
    } else {
        return EM_SWITCH_LINEAR;
    }
}

static i128 em_switch_normalize(i128 v, unsigned bits, bool sg)
{
    uint64_t mask = bits == 64 ? UINT64_MAX : UINT32_MAX;
    uint64_t u = static_cast<uint64_t>(v) & mask;
    if (sg && (u & (UINT64_C(1) << (bits - 1))))
        return static_cast<i128>(u) - (static_cast<i128>(1) << bits);
    return static_cast<i128>(u);
}

static int em_switch_compare(const void *a, const void *b)
{
    const em_switch_case *x = static_cast<const em_switch_case *>(a),
                         *y = static_cast<const em_switch_case *>(b);
    return (x->lo > y->lo) - (x->lo < y->lo);
}

VPRIV bool em_switch_prepare(em_switch_case *cases, uint32_t n, unsigned bits,
                             bool sg)
{
    for (auto &entry : common::vspan(cases, n)) {
        entry.lo = em_switch_normalize(entry.lo, bits, sg);
        entry.hi = em_switch_normalize(entry.hi, bits, sg);
        if (entry.lo > entry.hi)
            return false;
    }
    qsort(cases, n, sizeof *cases, em_switch_compare);
    for (uint32_t i = 1; i < n; i++)
        if (cases[i - 1].hi >= cases[i].lo)
            return false;
    return true;
}

VPRIV bool em_switch_bitset_plan(cc::Context *c, uint32_t body,
                                 uint32_t nlabels, unsigned bits, bool sg,
                                 em_switch_bitset_recipe *out)
{
    const cc::node *b = &c->nodes[body];
    em_switch_bitset_recipe r = {0};
    i128 hi = 0;
    uint32_t cases = 0, defaults = 0;
    bool ended = false;

    /* This is a bounded inspection of the direct statement list, not another
	 * traversal. Count agreement with the existing collector rejects any case
	 * hidden in a nested statement. Allocation and sorting are unnecessary. */
    if ((bits != 32 && bits != 64) || nlabels < 4 || nlabels > 65 ||
        b->op != cc::AST_NODE_BLOCK || b->c > 128)
        return false;
    for (uint32_t i = 0; i < b->c; i++) {
        uint32_t id = c->lists[b->b + i];
        const cc::node *s = &c->nodes[id];

        if (s->op != cc::AST_NODE_CASE) {
            defaults += s->op == cc::AST_NODE_DEFAULT;
            if (cases) {
                /* A default in the empty label run shares its destination;
				 * membership then adds no useful dispatch. */
                if (!ended && s->op == cc::AST_NODE_DEFAULT)
                    return false;
                ended = true;
            }
            continue;
        }
        if (ended || cases == 64)
            return false;
        i128 lo = em_switch_normalize(c->ipool[s->a], bits, sg);
        i128 top = em_switch_normalize(c->ipool[s->b], bits, sg);
        if (lo > top)
            return false;
        if (!cases) {
            r.lo = lo;
            hi = top;
        }
        i128 base;
        if (lo < r.lo) {
            base = lo;
        } else {
            base = r.lo;
        }
        if (top > hi)
            hi = top;
        if (static_cast<u128>(hi) - static_cast<u128>(base) >= 64)
            return false;
        if (base < r.lo)
            r.mask <<= static_cast<unsigned>(r.lo - base);
        r.lo = base;
        unsigned len = static_cast<unsigned>(top - lo) + 1;
        uint64_t run = (len == 64 ? UINT64_MAX : (UINT64_C(1) << len) - 1)
                       << static_cast<unsigned>(lo - base);
        if (r.mask & run)
            return false;
        r.mask |= run;
        r.node = id;
        cases++;
        /* The parser flattens a stacked run: only its last label has a body.
		 * A later case would therefore have a different destination. */
        ended = s->c != 0;
    }
    if (cases < 4 || cases + defaults != nlabels)
        return false;
    /* A zero base avoids subtraction when every case already fits a word. */
    if (r.lo >= 0 && hi < 64) {
        r.mask <<= static_cast<unsigned>(r.lo);
        r.lo = 0;
    }
    r.span = static_cast<uint8_t>(hi - r.lo);
    unsigned long selected;
    if (r.span == 63) {
        selected = UINT64_MAX;
    } else {
        selected = (UINT64_C(1) << (r.span + 1)) - 1;
    }
    if (r.mask == selected)
        return false;
    if (r.span < 32) {
        r.bits = 32;
    } else {
        r.bits = 64;
    }
    *out = r;
    return true;
}
