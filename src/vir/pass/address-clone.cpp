/*
 * address-clone (doc/PLAN-vir-passes.md, the port of codegen/vir/address-clone.cpp; x86-64): a
 * pointer plus a constant that several loads and stores use becomes one pointer addition in
 * front of each of them.
 *
 *     p = ptradd b, 776            p1 = ptradd b, 776;  load p1
 *     load p; ...; store p, x  =>  ...;  p2 = ptradd b, 776;  store p2, x
 *
 * A pointer addition with a single use, the next instruction's address, is its displacement
 * (the lowering folds it, arch/x64/vir/folds.cpp); with two or more uses it is a register of
 * its own and an lea.  The clones are single-use, so each folds, and `p` lives no longer: the
 * base does instead, which is live anyway where it is used again, and several offsets of one
 * base share it.  What keeps `p` (a call argument, a stored pointer) is left as it was; a `p`
 * all of whose uses were cloned goes.
 *
 * An indexed address whose base adds a constant, an element of a row of a table (zlib's crc32
 * braid: crc_braid_table[k][byte]), is rewritten so the constant comes last:
 *
 *     r = ptradd b, 1024                      p1 = ptradd b, x
 *     p = ptradd r, x;  load p        =>      p2 = ptradd p1, 1024;  load p2
 *
 * which the lowering makes one operand, 1024(b,x,4) with x's scale (folds.cpp,
 * x64::vir_memory_offset_fold), instead of an lea of the row and an access through it.
 *
 * An indexed address whose index is a sign-extended i32 sum of a constant (and then maybe scaled by
 * an element size) becomes the indexed part and a displacement:
 *
 *     e = ext.4s (add x, 257 nsw);  m = mul e, 4
 *     p = ptradd b, m;  load p      =>  w = ext.4s x;  m' = mul w, 4;  i = ptradd b, m'
 *                                       p1 = ptradd i, 1028;  load p1
 *
 * (zlib's dyn_ltree[lc + LITERALS + 1].Freq++: nsw makes the extension of the sum the sum of the
 * extensions).  The loads and stores of one such p in one block share the indexed part, each with
 * its own displacement; a base that is a pointer plus a constant adds its offset to it.  What no
 * longer has a use goes.
 *
 * Only for x86-64 (displacements reach +-2 GiB; arm64's scaled and unscaled immediates are a
 * few KiB and what the lowering folds there is decided by its own range), and not for the
 * addresses of frame slots, which the slot passes handle.  -fno-address-clone leaves it out.
 *
 * Which additions qualify depends only on the use counts before the pass, so it is decided
 * first; the blocks with a cloned use or an addition that goes are then rebuilt on the editing
 * layer (vir/edit.h).  Scratch: f->scratch per value, the uses in the low bits, ADDRESS_CLONE
 * flags above; a block to rebuild is marked in its terminator's word (a terminator has no uses).
 */
#include "../vir-internal.h"
#include "common/checked-arithmetic.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* per value: its uses, how many of them are the address of a load or store, and the marks */
constexpr uint32_t CLONE_QUALIFIES = 1u << 31, CLONE_REBUILD = 1u << 30,
                   CLONE_PRUNE = 1u << 29, /* goes when it has no use left */
    CLONE_SPLIT = 1u << 28, /* a load or store whose address is split */
    CLONE_ROW = 1u << 27, /* a load or store whose row addition moves behind */
    CLONE_KEEPS =
        1u << 22, /* a use other than an address (an indexed addition) */
    CLONE_COUNT = (1u << 22) - 1, CLONE_ADDRESS_SHIFT = 23,
                   CLONE_ADDRESS_MASK = 15u << CLONE_ADDRESS_SHIFT;

uint32_t uses_of(const uint32_t *s, uint32_t v)
{
    return s[v] & CLONE_COUNT;
}

uint32_t address_uses_of(const uint32_t *s, uint32_t v)
{
    return (s[v] & CLONE_ADDRESS_MASK) >> CLONE_ADDRESS_SHIFT;
}

void use_release(uint32_t *s, uint32_t v)
{
    if (uses_of(s, v) && uses_of(s, v) < CLONE_COUNT)
        s[v]--;
}

/* p is a pointer addition of a constant that fits a displacement to something not a slot */
bool clone_candidate(const vir::Function *f, uint32_t p)
{
    const vir::Insn *in = &f->insns[p];

    if (in->op != vir::Op::Ptradd)
        return false;
    const vir::Insn *base = &f->insns[in->a], *off = &f->insns[in->b];
    if (base->op == vir::Op::Slotaddr || off->op != vir::Op::Iconst)
        return false;
    auto k = static_cast<int64_t>(static_cast<uint64_t>(off->b) |
                                  static_cast<uint64_t>(off->c) << 32);
    /* (`ptradd @sym, 0` is a symbol address the vectorizer made once in front of a loop,
       -fhoist-loop-constants: no displacement to fold, and a clone in each use would bring
       back the lea in every round) */
    if (!k && base->op == vir::Op::Symaddr)
        return false;
    return k == static_cast<int32_t>(k);
}

/* p is a pointer addition of an index (not a constant) to something not a slot */
bool indexed_candidate(const vir::Function *f, uint32_t p)
{
    const vir::Insn *in = &f->insns[p];

    if (in->op != vir::Op::Ptradd || in->b < f->constant_count ||
        f->insns[in->a].op == vir::Op::Slotaddr)
        return false;
    /* (an index that is the extension of a sum, maybe scaled, is split instead) */
    const vir::Insn *ix = &f->insns[in->b];
    if (ix->op == vir::Op::Mul && ix->a >= f->constant_count)
        ix = &f->insns[ix->a];
    if (ix->op != vir::Op::Ext || ix->a < f->constant_count)
        return true;
    const vir::Insn *sum = &f->insns[ix->a];
    return sum->op != vir::Op::Add && sum->op != vir::Op::Sub;
}

/* q is a constant pointer addition to an indexed addition that is cloned: its base */
uint32_t indexed_base(const vir::Function *f, const uint32_t *s, uint32_t q)
{
    const vir::Insn *in = &f->insns[q];

    if (!clone_candidate(f, q) || in->a < f->constant_count ||
        !(s[in->a] & CLONE_QUALIFIES) || !indexed_candidate(f, in->a))
        return 0;
    return in->a;
}

/* whether the use of v by instruction i is one a clone of v can take: the address of a load
   or store, or the base of a constant addition all of whose uses are such addresses */
bool address_use(const vir::Function *f, const uint32_t *s, uint32_t i,
                 uint32_t v)
{
    const vir::Insn *in = &f->insns[i];

    /* (a byte load keeps the shared address: the lowering reads bytes of one address as a
       word, folds.cpp's x64_vir_big_endian_address_match) */
    if (in->op == vir::Op::Load)
        return in->a == v && VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    if (in->op == vir::Op::Store)
        return in->a == v && in->b != v;
    return in->a == v && clone_candidate(f, i) && address_uses_of(s, i) < 15 &&
           uses_of(s, i) == address_uses_of(s, i);
}

/* the address q reads, if q is a load or store whose address qualifies; else 0 */
uint32_t clone_address(const vir::Function *f, const uint32_t *s, uint32_t q)
{
    const vir::Insn *in = &f->insns[q];

    if (in->op != vir::Op::Load && in->op != vir::Op::Store)
        return 0;
    if (in->a >= f->insn_count || !(s[in->a] & CLONE_QUALIFIES))
        return 0;
    return in->a;
}

bool row_offset_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                              static_cast<uint64_t>(in->c) << 32);
    if (in->type == vir::Type::I32)
        *k = static_cast<int32_t>(in->b);
    return true;
}

/* the address p of load or store q is ptradd(ptradd(base, k), x), p of one use: the row
 * addition, else 0 */
uint32_t row_address(const vir::Function *f, const uint32_t *s, uint32_t q)
{
    const vir::Insn *in = &f->insns[q];
    int64_t k = 0;

    if (in->op != vir::Op::Load && in->op != vir::Op::Store)
        return 0;
    uint32_t p = in->a;
    if (p < f->constant_count || p >= f->insn_count || uses_of(s, p) != 1 ||
        f->insns[p].op != vir::Op::Ptradd)
        return 0;
    uint32_t row = f->insns[p].a, x = f->insns[p].b;
    if (row < f->constant_count || f->insns[row].op != vir::Op::Ptradd ||
        row_offset_constant(f, x, &k))
        return 0;
    if (f->insns[f->insns[row].a].op == vir::Op::Slotaddr ||
        !row_offset_constant(f, f->insns[row].b, &k) ||
        k != static_cast<int32_t>(k))
        return 0;
    if (!k && f->insns[f->insns[row].a].op == vir::Op::Symaddr)
        return 0; /* (a symbol address made once in front of a loop: see clone_candidate) */
    return row;
}

/* a constant integer value (an i32 sign-extended) */
bool address_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (v >= f->constant_count || in->op != vir::Op::Iconst)
        return false;
    if (in->type == vir::Type::I32)
        *k = static_cast<int32_t>(in->b);
    else
        *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                                  static_cast<uint64_t>(in->c) << 32);
    return true;
}

/* the parts of an address p = ptradd(base, [mul(] sext(x +- c) [, scale)]) (SPLIT) */
struct Split {
    uint32_t p, base, mul, extension, sum, x, row;
    int64_t scale, displacement;
};

/* The address of load or store q is such a p of one use, or of two that are both the address of
 * a load or store (counts: false when they were checked already), with the sum an i32 add or sub
 * that cannot overflow, and a base that is not a frame slot. */
bool split_match(const vir::Function *f, const uint32_t *s, uint32_t q,
                 bool counts, Split *m)
{
    const vir::Insn *in = &f->insns[q];
    int64_t k = 0, unused = 0;

    if (in->op != vir::Op::Load && in->op != vir::Op::Store)
        return false;
    uint32_t p = in->a;

    if (p < f->constant_count || p >= f->insn_count ||
        f->insns[p].op != vir::Op::Ptradd)
        return false;
    if (counts && uses_of(s, p) != 1 &&
        (uses_of(s, p) != 2 || address_uses_of(s, p) != 2))
        return false;
    uint32_t base = f->insns[p].a, ix = f->insns[p].b, mul = 0;
    int64_t scale = 1;

    if (ix >= f->constant_count && f->insns[ix].op == vir::Op::Mul &&
        f->insns[ix].type == vir::Type::I64 &&
        (!counts || uses_of(s, ix) == 1) &&
        address_constant(f, f->insns[ix].b, &scale) &&
        (scale == 2 || scale == 4 || scale == 8)) {
        mul =
            ix; /* (the index scaled by an element size: the displacement scales too) */
        ix = f->insns[ix].a;
    } else {
        scale = 1;
    }
    if (ix < f->constant_count || f->insns[ix].op != vir::Op::Ext ||
        f->insns[ix].type != vir::Type::I64 ||
        f->insns[ix].flags != (2 | vir::VirInsnFlagMs))
        return false;
    uint32_t sum = f->insns[ix].a;
    if (sum < f->constant_count ||
        (f->insns[sum].op != vir::Op::Add &&
         f->insns[sum].op != vir::Op::Sub) ||
        f->insns[sum].type != vir::Type::I32 ||
        !(f->insns[sum].flags & vir::VirInsnFlagNsw))
        return false;
    uint32_t x = f->insns[sum].a;

    if (!address_constant(f, f->insns[sum].b, &k) ||
        address_constant(f, x, &unused) ||
        f->insns[base].op == vir::Op::Slotaddr)
        return false;
    if (f->insns[sum].op == vir::Op::Sub)
        k = -k;
    k *= scale;
    uint32_t row =
        0; /* (a base that is itself a constant offset: its displacement joins this one) */
    int64_t row_offset = 0, joined = 0;

    if (base >= f->constant_count && f->insns[base].op == vir::Op::Ptradd &&
        address_constant(f, f->insns[base].b, &row_offset) &&
        f->insns[f->insns[base].a].op != vir::Op::Slotaddr &&
        (row_offset || f->insns[f->insns[base].a].op != vir::Op::Symaddr) &&
        common::checked_add(k, row_offset, &joined) &&
        joined == static_cast<int32_t>(joined)) {
        row = base;
        base = f->insns[base].a;
        k = joined;
    }
    *m = Split{.p = p,
               .base = base,
               .mul = mul,
               .extension = ix,
               .sum = sum,
               .x = x,
               .row = row,
               .scale = scale,
               .displacement = k};
    return true;
}

/* the integer constant k of type ty, inserted in the open block */
uint32_t constant_insert(vir::Editor *ed, vir::Type ty, int64_t k, uint32_t at)
{
    auto u = static_cast<uint64_t>(k);

    return ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                .type = ty,
                                .flags = 0,
                                .a = 0,
                                .b = static_cast<uint32_t>(u),
                                .c = static_cast<uint32_t>(u >> 32)},
                      at);
}

/* the instructions of split m in front of access q: the indexed part (*indexed, made by the
 * first access of p in the block) and q's own displacement; q's address is the last */
uint32_t split_emit(vir::Editor *ed, const Split &m, uint32_t q,
                    uint32_t *indexed)
{
    vir::Function *f = ed->f;
    const vir::Insn &p = f->insns[m.p];

    if (!*indexed) {
        uint32_t index =
            ed->insert(vir::Insn{.op = vir::Op::Ext,
                                 .type = vir::Type::I64,
                                 .flags = f->insns[m.extension].flags,
                                 .a = m.x,
                                 .b = 0,
                                 .c = 0},
                       q);
        if (m.mul) {
            uint32_t scale = constant_insert(ed, vir::Type::I64, m.scale, q);
            /* (no nsw or nuw: this multiplies x, not x + c) */
            auto scale_flags = static_cast<uint16_t>(
                f->insns[m.mul].flags &
                ~static_cast<uint32_t>(vir::VirInsnFlagNsw |
                                       vir::VirInsnFlagNuw));

            index = ed->insert(vir::Insn{.op = vir::Op::Mul,
                                         .type = vir::Type::I64,
                                         .flags = scale_flags,
                                         .a = index,
                                         .b = scale,
                                         .c = 0},
                               q);
        }
        *indexed = ed->insert(vir::Insn{.op = vir::Op::Ptradd,
                                        .type = vir::Type::Ptr,
                                        .flags = p.flags,
                                        .a = m.base,
                                        .b = index,
                                        .c = 0},
                              q);
    }
    uint32_t displacement =
        constant_insert(ed, vir::Type::I64, m.displacement, q);

    return ed->insert(vir::Insn{.op = vir::Op::Ptradd,
                                .type = vir::Type::Ptr,
                                .flags = p.flags,
                                .a = *indexed,
                                .b = displacement,
                                .c = 0},
                      q);
}

} // namespace

bool address_clone_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *s = f->scratch;
    bool any = false;

    if (f->target != vir::Target::X8664linux)
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        s[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            vir::OperandIterator it;
            const uint32_t *p = nullptr;

            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count && uses_of(s, *p) < CLONE_COUNT)
                    s[*p]++;
            if ((f->insns[i].op == vir::Op::Load ||
                 f->insns[i].op == vir::Op::Store) &&
                f->insns[i].a < f->insn_count &&
                address_uses_of(s, f->insns[i].a) < 15)
                s[f->insns[i].a] += 1u << CLONE_ADDRESS_SHIFT;
        }
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            vir::OperandIterator it;
            const uint32_t *p = nullptr;

            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count && !address_use(f, s, i, *p))
                    s[*p] |= CLONE_KEEPS;
            /* (a byte load through a constant offset keeps the indexed base too: the word read
               of bytes at p + 16 and p + 17 needs them on one p) */
            const vir::Insn *in = &f->insns[i];
            if (in->op == vir::Op::Load &&
                !VIR_INSN_FLAG_WIDTH_LOG2(in->flags) &&
                in->a >= f->constant_count && in->a < f->insn_count &&
                clone_candidate(f, in->a) &&
                f->insns[in->a].a >= f->constant_count)
                s[f->insns[in->a].a] |= CLONE_KEEPS;
        }
    }
    /* (an indexed addition all of whose uses take a clone is one in front of each: base, index
       and the access's displacement are one operand) */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            /* (a saturated count is not known: its decrements could reach 0 with uses left) */
            if (uses_of(s, i) >= 2 && uses_of(s, i) < CLONE_COUNT &&
                (clone_candidate(f, i) ||
                 (indexed_candidate(f, i) && !(s[i] & CLONE_KEEPS))))
                s[i] |= CLONE_QUALIFIES;
    }
    /* each cloned use leaves its addition one use fewer; the blocks of those uses rebuilt.  A
       split access leaves its address one fewer: when that was the last, the address, the
       product, the extension and the sum lose theirs (and go if that was their last), and a
       base that is a constant offset */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        for (uint32_t i = k->first; t && i < k->first + k->insn_count; i++) {
            uint32_t p = clone_address(f, s, i), row = 0,
                     indexed = indexed_base(f, s, i);
            Split m;

            if (indexed) {
                s[indexed]--;
                s[t] |= CLONE_REBUILD;
                any = true;
                continue;
            }
            if (!p && !split_match(f, s, i, true, &m))
                row = row_address(f, s, i);
            if (row) {
                s[f->insns[i].a]--, s[row]--;
                s[f->insns[i].a] |= CLONE_PRUNE, s[row] |= CLONE_PRUNE;
                s[i] |= CLONE_ROW;
                s[t] |= CLONE_REBUILD;
                any = true;
            } else if (p) {
                s[p]--;
                s[t] |= CLONE_REBUILD;
                any = true;
            } else if (split_match(f, s, i, true, &m)) {
                s[i] |= CLONE_SPLIT;
                s[t] |= CLONE_REBUILD;
                any = true;
                use_release(s, m.p);
                if (uses_of(s, m.p))
                    continue;
                s[m.p] |= CLONE_PRUNE;
                if (m.row)
                    use_release(s, m.row), s[m.row] |= CLONE_PRUNE;
                if (m.mul)
                    use_release(s, m.mul), s[m.mul] |= CLONE_PRUNE;
                use_release(s, m.extension);
                s[m.extension] |= CLONE_PRUNE;
                if (!uses_of(s, m.extension)) {
                    use_release(s, m.sum);
                    s[m.sum] |= CLONE_PRUNE;
                }
            }
        }
    }
    if (!any)
        return false;
    /* an addition left with no use goes: its block is rebuilt too */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        for (uint32_t i = k->first; t && i < k->first + k->insn_count; i++)
            if ((s[i] & (CLONE_QUALIFIES | CLONE_PRUNE)) && !uses_of(s, i))
                s[t] |= CLONE_REBUILD;
    }
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t first = f->blocks[b].first, n = f->blocks[b].insn_count,
                 t = vir::block_terminator(f, b), indexed_of = 0, indexed = 0,
                 indexed_x = 0, indexed_flags = 0;
        int64_t indexed_scale = 0;

        if (!t || !(s[t] & CLONE_REBUILD))
            continue;
        ed.block_restart(b);
        for (uint32_t i = first; i < first + n; i++) {
            uint32_t p = clone_address(f, s, i);
            Split m;

            if ((s[i] & (CLONE_QUALIFIES | CLONE_PRUNE)) && !uses_of(s, i))
                continue; /* (no use left) */
            if (s[i] & CLONE_ROW) {
                const vir::Insn *a = &f->insns[f->insns[i].a];
                const vir::Insn *row = &f->insns[a->a];
                vir::Insn moved = *a, offset = *row;

                moved.a = row->a, moved.b = a->b;
                uint32_t pi = ed.insert(moved, i);
                offset.a = pi;
                uint32_t po = ed.insert(offset, i), q = ed.copy(i);
                if (q)
                    f->insns[q].a = po;
                continue;
            }
            if (s[i] & CLONE_SPLIT) {
                if (!split_match(f, s, i, false, &m))
                    VBUG("address-clone: a split access does not match again");
                /* (the indexed part is shared by every access of the block whose base, index
                   value and scale are the same, whichever sum of x it came from) */
                if (indexed_of != m.base || indexed_x != m.x ||
                    indexed_scale != m.scale ||
                    indexed_flags != f->insns[m.extension].flags)
                    indexed = 0;
                indexed_of = m.base;
                indexed_x = m.x;
                indexed_scale = m.scale;
                indexed_flags = f->insns[m.extension].flags;
                uint32_t offset = split_emit(&ed, m, i, &indexed),
                         q = ed.copy(i);

                if (q)
                    f->insns[q].a = offset;
                continue;
            }
            uint32_t base = indexed_base(f, s, i);
            if (base) {
                uint32_t clone = ed.insert(f->insns[base], i), q = ed.copy(i);
                if (q)
                    f->insns[q].a = clone;
                continue;
            }
            if (!p) {
                ed.copy(i);
                continue;
            }
            vir::Insn cloned = f->insns[p];
            base = indexed_base(f, s, p);
            if (base)
                cloned.a = ed.insert(f->insns[base], i);
            uint32_t clone = ed.insert(cloned, i), q = ed.copy(i);
            if (q)
                f->insns[q].a = clone;
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
