/* variable-items.c: items whose size the layout decides (.prefalign, alignment after one, a LEB128 of a
 * label difference, .skip with a layout-dependent count, x86-64 jmp/jcc) and their relaxation at the
 * end of assembly, MC's relaxOnce loop.
 *
 * During assembly each such item is a record that ends a frag; as_variable_items_finish (called by
 * as_end before CFI and DWARF are encoded) lays all frags out, then repeats passes until no size
 * changes, and fails if 64 passes do not converge.  Jumps are judged against the previous pass's
 * layout (the stale offsets MC uses), alignments and LEBs against the live one: this difference is
 * what makes the output byte-identical to clang's, so do not "simplify" it.  The size tree and ranks
 * live in the context's definitions region for the duration of the run. */
#include <array>
#include <bit>
#include "as-internal.h"

namespace as
{

/* After relaxation, debug encoders only read the layout until they append
 * their completed table. Cache the offsets once for that immutable interval. */
VPRIV void fragment_offsets_cache(obj::ElfObj *o)
{
    for (uint32_t s = 1; s < o->nsec; s++) {
        uint64_t off = 0;
        for (uint32_t f = s; f; f = obj::elf_frag(o, f)->next) {
            obj::ElfFrag *p = obj::elf_frag(o, f);
            p->base = off;
            off += p->size;
        }
    }
}

/* ---------------------------------------------------------------- .prefalign */

/* close the current frag with a variable-size item; what follows goes to a new frag */
VPRIV as::VariableItem *variable_item_add(as::Context *a, int kind)
{
    if (a->variable_item_count == a->variable_item_capacity) {
        uint32_t nc;
        if (a->variable_item_capacity) {
            nc = a->variable_item_capacity * 2;
        } else {
            nc = 64;
        }
        void *t =
            as::region_alloc(&a->definitions, sizeof *a->variable_items * nc);
        if (a->variable_item_count)
            memcpy(t, a->variable_items,
                   sizeof *a->variable_items * a->variable_item_count);
        a->variable_items = static_cast<as::VariableItem *>(t);
        a->variable_item_capacity = nc;
    }
    as::VariableItem *v = &a->variable_items[a->variable_item_count++];
    memset(v, 0, sizeof *v);
    v->kind = static_cast<uint8_t>(kind);
    v->fragment = a->fragment_current;
    a->fragment_current = obj::elf_split(a->object, a->fragment_current);
    return v;
}

/* Start the branch in its short form; relaxation chooses its final width. */
static as::VariableItem *short_branch_add(as::Context *a, int cc)
{
    as::VariableItem *it =
        as::variable_item_add(a, as::AS_VARIABLE_ITEM_X64_BRANCH);
    it->code = static_cast<uint8_t>(cc);
    it->size = 2;
    return it;
}

/* Compiler jump to an ordinary label. The fresh item is already zeroed. */
VPRIV int variable_item_label_branch_add(as::Context *a, int cc,
                                         uint32_t symbol)
{
    obj::elf_code(a->object, a->fragment_current);
    obj::elf_reg(a->object, symbol);
    as::short_branch_add(a, cc)->value.add = symbol;
    return 0;
}

VPRIV int variable_item_branch_add(as::Context *a, int cc, as::Value v, int mod)
{
    (void)mod;
    obj::elf_code(a->object, a->fragment_current);
    as::value_fold(a, &v);
    obj::elf_reg(a->object,
                 v.add); /* register in fixup order, as LLVM MC does */
    obj::elf_reg(a->object, v.sub);
    as::short_branch_add(a, cc)->value = v;
    return 0;
}

/* .prefalign p2, end, nop|fill: align to min(2^p2, the power of two that
 * holds [here, end)) (MC) */
VPRIV int directive_prefalign(as::Context *a, const char *p, const char *e)
{
    int64_t p2, fill = 0;
    if (as::expression_absolute_parse(a, &p, e, &p2))
        return -1;
    if (p2 < 0 || p2 > 16)
        return as::error_report(a, "invalid alignment");
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected a comma");
    as::Text nm = as::text_first_word(as::whitespace_skip(p + 1, e), e);
    if (!nm.length)
        return as::error_report(a, "expected symbol name");
    uint32_t y = as::symbol_intern(a, nm.text, nm.length);
    p = as::whitespace_skip(nm.text + nm.length, e);
    int nop = 0;
    if (p < e && *p == ',') {
        p = as::whitespace_skip(p + 1, e);
        if (e - p >= 3 && !memcmp(p, "nop", 3)) {
            nop = 1;
            p += 3;
        } else if (as::expression_absolute_parse(a, &p, e, &fill))
            return -1;
    }
    as::VariableItem *v =
        as::variable_item_add(a, as::AS_VARIABLE_ITEM_PREFALIGN);
    v->end_symbol = y;
    v->log2_alignment = static_cast<uint8_t>(p2);
    v->code = static_cast<uint8_t>(nop);
    v->fill = static_cast<uint8_t>(fill);
    return 0;
}

/* sizes before the variable items are final: offsets with the current estimates */
static _Thread_local const uint64_t *
    variable_sizes_previous; /* sizes of the previous relaxation pass (MC's stale offsets), or NULL */

/* Section ids grow upwards, continuation/subsection ids downwards. Keep the
 * index dense without allocating a table for the unused reservation. */
static uint32_t variable_item_index(obj::ElfObj *o, uint32_t f)
{
    if (f < o->nsec) {
        return f;
    } else {
        return o->nsec +
               static_cast<uint32_t>(o->frags.cap / sizeof(obj::ElfFrag)) - 1 -
               f;
    }
}

static uint64_t variable_offset_sum(as::Context *a, uint32_t i)
{
    uint64_t sum = 0;
    for (; i; i &= i - 1)
        sum += a->variable_size_tree[i];
    return sum;
}

static void variable_offset_add(as::Context *a, uint32_t i, uint64_t delta)
{
    /* Unsigned wrap also represents a size decrease. */
    for (; i <= a->variable_rank_count; i += i & -i)
        a->variable_size_tree[i] += delta;
}

static uint64_t fragment_base(as::Context *a, uint32_t frag)
{
    obj::ElfObj *o = a->object;
    if (a->variable_rank) {
        uint32_t rank = a->variable_rank[as::variable_item_index(o, frag)];
        if (as::variable_sizes_previous)
            return a->variable_offsets_previous[rank];
        uint32_t first = a->variable_rank[as::variable_item_index(
            o, obj::elf_frag(o, frag)->sec)];
        return as::variable_offset_sum(a, rank - 1) -
               as::variable_offset_sum(a, first - 1);
    }
    uint64_t off = 0;
    for (uint32_t f = obj::elf_frag(o, frag)->sec; f && f != frag;
         f = obj::elf_frag(o, f)->next) {
        off += obj::elf_frag(o, f)->size;
        if (obj::elf_frag(o, f)->cont && obj::elf_frag(o, f)->aux) {
            if (as::variable_sizes_previous) {
                off +=
                    as::variable_sizes_previous[obj::elf_frag(o, f)->aux - 1];
            } else {
                off += a->variable_items[obj::elf_frag(o, f)->aux - 1].size;
            }
        }
    }
    return off;
}

static int symbol_section_offset(as::Context *a, uint32_t y, uint32_t *sec,
                                 int64_t *off)
{
    obj::ElfSym *s = obj::elf_symp(a->object, y);
    if (!(s->flags & obj::ESYM_DEFINED) || (s->flags & obj::ESYM_ABS))
        return -1;
    *sec = obj::elf_frag(a->object, s->frag)->sec;
    *off = static_cast<int64_t>(as::fragment_base(a, s->frag) + s->value);
    return 0;
}

static int value_fits_int8(int64_t v)
{
    return v >= -128 && v <= 127;
}

static int leb128_length(int64_t v, int sgn)
{
    std::array<uint8_t, 16> t;
    as::ByteSpan b = {.p = t.data(), .n = 0};
    if (sgn)
        as::leb128_signed_append(&b, v);
    else
        as::leb128_unsigned_append(&b, static_cast<uint64_t>(v));
    return static_cast<int>(b.n);
}

/* v under the current layout: label differences in one section, deferred expressions */
static int value_evaluate_in_layout(as::Context *a, as::Value v, int64_t *out,
                                    int depth)
{
    int64_t x = v.c, k[2] = {0, 0};
    uint32_t y[2] = {v.add, v.sub}, sc[2] = {0, 0};
    std::array<int, 2> rel = {0, 0};
    if (depth > 64)
        return -1;
    for (int i = 0; i < 2; i++) {
        if (!y[i])
            continue;
        obj::ElfSym *s = obj::elf_symp(a->object, y[i]);
        int op;
        obj::ElfVal ex, ey;
        if (s->flags & obj::ESYM_ABS)
            k[i] = static_cast<int64_t>(s->value);
        else if (obj::elf_expr_get(a->object, y[i], &op, &ex, &ey)) {
            int64_t p, q;
            if (as::value_evaluate_in_layout(a, ex, &p, depth + 1) ||
                as::value_evaluate_in_layout(a, ey, &q, depth + 1) ||
                !obj::elf_expr_op(op, p, q, &k[i]))
                return -1;
        } else if (!as::symbol_section_offset(a, y[i], &sc[i], &k[i]))
            rel[static_cast<size_t>(i)] = 1;
        else
            return -1;
    }
    if (rel[0] != rel[1] || (rel[0] && sc[0] != sc[1]))
        return -1;
    *out = x + k[0] - k[1];
    return 0;
}

static int variable_item_evaluate(as::Context *a, as::VariableItem *v,
                                  int64_t *val)
{
    int64_t x = v->value.c, o1 = 0, o2 = 0;
    uint32_t s1 = 0, s2 = 0;
    if (v->value.add && as::symbol_section_offset(a, v->value.add, &s1, &o1))
        return -1;
    if (v->value.sub && as::symbol_section_offset(a, v->value.sub, &s2, &o2))
        return -1;
    if (v->value.add && v->value.sub && s1 != s2)
        return -1;
    if (v->value.add && !v->value.sub)
        return -1;
    if (v->value.add)
        x += o1 - o2;
    *val = x;
    return 0;
}

/* MC's relaxation: recompute every size until none changes, then emit */
VPRIV void variable_items_finish(as::Context *a)
{
    obj::ElfObj *o = a->object;
    for (uint32_t i = 0; i < a->variable_item_count; i++)
        obj::elf_frag(o, a->variable_items[i].fragment)->aux = i + 1;
    uint32_t count =
        o->nsec + static_cast<uint32_t>(o->frags.cap / sizeof(obj::ElfFrag)) -
        1 - o->nfrag;
    a->variable_rank = static_cast<uint32_t *>(
        as::region_alloc(&a->definitions, sizeof(uint32_t) * count));
    a->variable_size_tree = static_cast<uint64_t *>(
        as::region_alloc(&a->definitions, sizeof(uint64_t) * count));
    a->variable_offsets_previous = static_cast<uint64_t *>(
        as::region_alloc(&a->definitions, sizeof(uint64_t) * count));
    memset(a->variable_size_tree, 0, sizeof(uint64_t) * count);
    a->variable_rank_count = count - 1;
    uint32_t rank = 0;
    for (uint32_t s = 1; s < o->nsec; s++)
        for (uint32_t f = s; f; f = obj::elf_frag(o, f)->next) {
            obj::ElfFrag *p = obj::elf_frag(o, f);
            a->variable_rank[as::variable_item_index(o, f)] = ++rank;
            as::variable_offset_add(
                a, rank,
                p->size + (p->cont && p->aux
                               ? a->variable_items[p->aux - 1].size
                               : 0));
        }
    auto *prev = static_cast<uint64_t *>(as::region_alloc(
        &a->definitions, sizeof(uint64_t) * (a->variable_item_count + 1)));
    /* pass -1 lays out the items with every jump short (MC's first layout); then each pass
	   relaxes the jumps against the previous pass's layout and lays the rest out again */
    for (int it = -1;; it++) {
        int changed = 0;
        for (uint32_t i = 0; i < a->variable_item_count; i++)
            prev[i] = a->variable_items[i].size;
        /* Jumps see the whole previous pass, while alignments/LEBs see the
		 * live layout, including size changes earlier in this pass. */
        for (uint32_t s = 1; s < o->nsec; s++) {
            uint64_t off = 0;
            for (uint32_t f = s; f; f = obj::elf_frag(o, f)->next) {
                obj::ElfFrag *p = obj::elf_frag(o, f);
                a->variable_offsets_previous
                    [a->variable_rank[as::variable_item_index(o, f)]] = off;
                off += p->size + (p->cont && p->aux ? prev[p->aux - 1] : 0);
            }
        }
        for (uint32_t i = 0; i < a->variable_item_count; i++) {
            as::VariableItem *v = &a->variable_items[i];
            uint64_t end = as::fragment_base(a, v->fragment) +
                           obj::elf_frag(o, v->fragment)->size,
                     ns = 0;
            if (v->kind == as::AS_VARIABLE_ITEM_PREFALIGN ||
                v->kind == as::AS_VARIABLE_ITEM_ALIGN) {
                uint64_t al = static_cast<uint64_t>(1) << v->log2_alignment;
                if (v->kind == as::AS_VARIABLE_ITEM_PREFALIGN) {
                    uint32_t nf = obj::elf_frag(o, v->fragment)->cont, sc;
                    int64_t eo;
                    if (as::symbol_section_offset(a, v->end_symbol, &sc, &eo) ||
                        sc != obj::elf_frag(o, v->fragment)->sec) {
                        as::error_report(a, ".prefalign: the end symbol must "
                                            "follow in the same section");
                        return;
                    }
                    uint64_t size =
                        static_cast<uint64_t>(eo) - as::fragment_base(a, nf);
                    al = 1;
                    while (al < size &&
                           al < (static_cast<uint64_t>(1) << v->log2_alignment))
                        al <<= 1;
                    if (o->machine ==
                        obj::
                            EM_X86_64) { /* x86: never lowered (a size and an alignment inside can oscillate) */
                        if (al < static_cast<uint64_t>(v->value.c))
                            al = static_cast<uint64_t>(v->value.c);
                        v->value.c = static_cast<int64_t>(al);
                    }
                }
                ns = (al - (end & (al - 1))) & (al - 1);
                if (v->max && ns > v->max)
                    ns = 0;
                if (v->kind == as::AS_VARIABLE_ITEM_PREFALIGN) {
                    obj::ElfSec *s =
                        obj::elf_sec(o, obj::elf_frag(o, v->fragment)->sec);
                    auto lg = static_cast<unsigned>(std::countr_zero(al));
                    if (lg > s->align)
                        s->align = lg;
                }
            } else if (v->kind == as::AS_VARIABLE_ITEM_SKIP) {
                int64_t x;
                as::variable_sizes_previous = prev;
                int r = as::value_evaluate_in_layout(a, v->value, &x, 0);
                as::variable_sizes_previous = nullptr;
                if (r) {
                    as::error_report(a, "expected absolute expression");
                    return;
                }
                if (x > 0) {
                    ns = static_cast<uint64_t>(x);
                } else {
                    ns = 0;
                }
            } else if (v->kind == as::AS_VARIABLE_ITEM_X64_BRANCH) {
                /* the short form while the target is a local label of this section within reach */
                uint64_t big;
                if (v->code == 16) {
                    big = 5;
                } else {
                    big = 6;
                }
                as::Value t = v->value;
                uint32_t sc;
                int64_t to = 0;

                as::value_fold(a, &t);
                ns = v->size;
                if (ns == 2 && it >= 0) {
                    obj::ElfSym *y;
                    if (t.add) {
                        y = obj::elf_symp(o, t.add);
                    } else {
                        y = nullptr;
                    }
                    int r;

                    uint64_t pend;

                    /* MC's relaxOnce walks the section with live offsets: a backward jump sees the
					   live layout; a forward one the previous pass's for both ends (its Stretch keeps
					   "old target - old source") */
                    if (y && (y->flags & obj::ESYM_DEFINED) &&
                        !(y->flags & obj::ESYM_ABS) &&
                        a->variable_rank[as::variable_item_index(o, y->frag)] >
                            a->variable_rank[as::variable_item_index(
                                o, v->fragment)])
                        as::variable_sizes_previous = prev;
                    pend = as::fragment_base(a, v->fragment) +
                           obj::elf_frag(o, v->fragment)->size;
                    r = !y || t.sub || !obj::pcrel_resolves_locally(o, y) ||
                        as::symbol_section_offset(a, t.add, &sc, &to) ||
                        sc != obj::elf_frag(o, v->fragment)->sec;
                    as::variable_sizes_previous = nullptr;
                    if (r || !as::value_fits_int8(
                                 to + t.c - static_cast<int64_t>(pend + 2)))
                        ns = big;
                }
            } else {
                int64_t x;
                if (as::variable_item_evaluate(a, v, &x)) {
                    as::error_report(a, "expected absolute expression");
                    return;
                }
                ns = static_cast<uint64_t>(
                    as::leb128_length(x, v->kind == as::AS_VARIABLE_ITEM_SLEB));
                if (ns < v->size)
                    ns = v->size; /* never shrink: converges */
            }
            if (ns != v->size) {
                if (obj::elf_frag(o, v->fragment)->cont)
                    as::variable_offset_add(
                        a,
                        a->variable_rank[as::variable_item_index(o,
                                                                 v->fragment)],
                        ns - v->size);
                v->size = ns;
                changed = 1;
            }
        }
        if (!changed && it >= 0)
            break;
        if (it == 64) {
            as::error_report(a, "relaxation did not converge");
            return;
        }
    }
    for (uint32_t i = 0; i < a->variable_item_count; i++) {
        as::VariableItem *v = &a->variable_items[i];
        uint64_t pad = v->size;
        obj::elf_frag(o, v->fragment)->aux = 0;
        if (!pad)
            continue;
        uint64_t qoff = obj::elf_frag(o, v->fragment)->size;
        uint8_t *q = obj::elf_grow(o, v->fragment, pad);
        if (v->kind == as::AS_VARIABLE_ITEM_X64_BRANCH) {
            as::Value t = v->value;

            as::value_fold(a, &t);
            if (pad == 2) {
                uint32_t sc;
                int64_t to = 0;

                as::symbol_section_offset(a, t.add, &sc, &to);
                uint8_t selected;
                if (v->code == 16) {
                    selected = 0xeb;
                } else {
                    selected = static_cast<uint8_t>(0x70 + v->code);
                }
                q[0] = static_cast<uint8_t>(selected);
                q[1] = static_cast<uint8_t>(
                    to + t.c -
                    static_cast<int64_t>(as::fragment_base(a, v->fragment) +
                                         qoff + 2));
                continue;
            }
            if (v->code == 16) {
                q[0] = 0xe9;
            } else {
                q[0] = 0x0f;
                q[1] = static_cast<uint8_t>(0x80 + v->code);
            }
            memset(q + pad - 4, 0, 4);
            t.c -= 4;
            obj::elf_fixup(o, v->fragment, qoff + pad - 4, q + pad - 4,
                           R_X86_64_PLT32, t); /* (MC: every branch) */
            continue;
        }
        if (v->kind == as::AS_VARIABLE_ITEM_ULEB ||
            v->kind == as::AS_VARIABLE_ITEM_SLEB) {
            int64_t x;
            as::variable_item_evaluate(a, v, &x);
            std::array<uint8_t, 16> t;
            as::ByteSpan b = {.p = t.data(), .n = 0};
            if (v->kind == as::AS_VARIABLE_ITEM_SLEB)
                as::leb128_signed_append(&b, x);
            else
                as::leb128_unsigned_append(&b, static_cast<uint64_t>(x));
            if (b.n <
                pad) { /* padded to the relaxed size (MC: padding bytes 0x80 ..) */
                t[b.n - 1] |= 0x80;
                while (b.n < pad - 1) {
                    if (v->kind == as::AS_VARIABLE_ITEM_SLEB && x < 0) {
                        t[b.n++] = 0xff;
                    } else {
                        t[b.n++] = 0x80;
                    }
                }
                if (v->kind == as::AS_VARIABLE_ITEM_SLEB && x < 0) {
                    t[b.n++] = 0x7f;
                } else {
                    t[b.n++] = 0;
                }
            }
            memcpy(q, t.data(), pad);
            continue;
        }
        if (!v->code || v->kind == as::AS_VARIABLE_ITEM_SKIP) {
            memset(q, v->fill, pad);
            continue;
        }
        if (o->machine == obj::EM_X86_64) {
            obj::elf_x86_nops(q, pad);
            continue;
        }
        uint64_t z = pad & 3;
        memset(q, 0, z);
        for (q += z, pad -= z; pad; pad -= 4, q += 4) {
            q[0] = 0x1f;
            q[1] = 0x20;
            q[2] = 0x03;
            q[3] = 0xd5;
        }
    }
    a->variable_rank = nullptr;
}

} // namespace as
