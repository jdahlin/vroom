/*
 * slot_colour: stack colouring.  Slots whose lifetimes never overlap get one
 * piece of frame storage (the lowerings lay out one object per group).
 *
 * A slot that is not exposed (6.4) is accessed only through pointers based on
 * it (6.3), and those uses are all visible: the operands of loads, stores,
 * memcpy, memset, atomics, va_start/va_arg, icmp and psub whose pointer is
 * based on the slot.  Its contents matter at a point only if an access
 * reaches the point and an access follows it, so the slot is live where
 * "some access reaches here" and "some access is reachable from here" both
 * hold (no lifetime markers: a loop keeps a slot it accesses live through
 * the whole loop).  Two slots that are live together interfere.  Exposed,
 * incoming (param) and caller-pinned (`apart`) slots keep their own storage.
 * The CFG includes invoke's edges to landing pads; a call that returns twice
 * is the caller's to see (it passes everything apart).
 */
#include <bit>
#include "vir-internal.h"
#include "common/span.h"

namespace vir
{

constexpr uint32_t SLOT_COLOUR_MAX_SLOTS = 1024;

struct SlotColourScratch {
    uint64_t *base;   /* per value: the slots it is based on (W words) */
    uint64_t *access; /* per instruction: the slots it accesses (W words) */
    uint64_t *reach_in, *reach_out, *live_in, *live_out; /* per block */
    uint64_t *interfere;                                 /* per slot */
    uint64_t *after; /* per instruction of one block: live after it */
    uint64_t *excluded, *active, *group_mask;
    uint64_t *members; /* per group: its slots */
    uint64_t *sealed;  /* groups that are an excluded slot's own (bits) */
    uint32_t *succ_off, *succ, *order;
};

static void slot_colour_identity(const vir::Function *f, uint32_t *group,
                                 uint64_t *group_size, uint32_t *group_align)
{
    for (uint32_t s = 0; s < f->slot_count; s++) {
        group[s] = s;
        group_size[s] = f->slot[s].size;
        group_align[s] = f->slot[s].align;
    }
}

static bool slot_colour_or(uint64_t *dst, const uint64_t *src, uint32_t w)
{
    bool changed = false;

    for (uint32_t k = 0; k < w; k++) {
        uint64_t n = dst[k] | src[k];

        changed = changed || n != dst[k];
        dst[k] = n;
    }
    return changed;
}

static bool slot_colour_any(const uint64_t *m, uint32_t w)
{
    for (uint32_t k = 0; k < w; k++)
        if (m[k])
            return true;
    return false;
}

/* operand position as verify_exposure_use counts it */
static uint32_t slot_colour_position(const vir::Function *f, const vir::Insn *x,
                                     const vir::OperandIterator *it,
                                     const uint32_t *p)
{
    if (x->op == vir::VIR_OP_BR)
        return static_cast<uint32_t>(p - &f->extra[x->c]);
    return it->pos;
}

/* every slot in m interferes with every other slot in m */
static void slot_colour_clique(SlotColourScratch *x, const uint64_t *m,
                               uint32_t w)
{
    for (uint32_t k = 0; k < w; k++)
        for (uint64_t bits = m[k]; bits; bits &= bits - 1) {
            uint32_t s = k * 64 + static_cast<uint32_t>(std::countr_zero(
                                      static_cast<uint64_t>(bits)));

            slot_colour_or(&x->interfere[static_cast<size_t>(s) * w], m, w);
        }
}

uint32_t slot_colour(vir::Function *f, const uint8_t *apart, uint32_t *group,
                     uint64_t *group_size, uint32_t *group_align,
                     uint8_t *alone)
{
    uint32_t n = f->slot_count, nb = f->block_count, ni = f->insn_count,
             w = (n + 63) / 64, nsucc = 0, longest = 0, groups = 0;
    SlotColourScratch x = {};
    bool changed;
    uint64_t *memory;
    uint32_t *lists;
    size_t words;

    slot_colour_identity(f, group, group_size, group_align);
    if (alone)
        memset(alone, 1, n);
    if (n < 2 || n > SLOT_COLOUR_MAX_SLOTS || !nb)
        return n;
    for (uint32_t b = 0; b < nb; b++) {
        uint32_t t = vir::block_terminator(f, b);

        if (f->blocks[b].insn_count > longest)
            longest = f->blocks[b].insn_count;
        if (t && vir::opcode_is_terminator(f->insns[t].op)) {
            vir::Insn in = f->insns[t];
            vir::OperandIterator it;

            vir::operand_iterator_init(&it, f, &in, true);
            while (vir::operand_iterator_next(&it))
                nsucc++;
        }
    }
    words = (static_cast<size_t>(ni) * 2 + static_cast<size_t>(nb) * 4 +
             2 * static_cast<size_t>(n) + longest + 4) *
            w;
    memory = static_cast<uint64_t *>(calloc(words, sizeof(uint64_t)));
    lists = static_cast<uint32_t *>(
        calloc(static_cast<size_t>(nb) + 1 + nsucc + n, sizeof(uint32_t)));
    if (!memory || !lists) {
        free(memory);
        free(lists);
        return n;
    }
    x.base = memory;
    x.access = x.base + static_cast<size_t>(ni) * w;
    x.reach_in = x.access + static_cast<size_t>(ni) * w;
    x.reach_out = x.reach_in + static_cast<size_t>(nb) * w;
    x.live_in = x.reach_out + static_cast<size_t>(nb) * w;
    x.live_out = x.live_in + static_cast<size_t>(nb) * w;
    x.interfere = x.live_out + static_cast<size_t>(nb) * w;
    x.after = x.interfere + static_cast<size_t>(n) * w;
    x.excluded = x.after + static_cast<size_t>(longest) * w;
    x.active = x.excluded + w;
    x.group_mask = x.active + w; /* the reached set while walking a block */
    x.sealed = x.group_mask + w;
    x.members = x.sealed + w;
    x.succ_off = lists;
    x.succ = x.succ_off + nb + 1;
    x.order = x.succ + nsucc;

    /* successors */
    nsucc = 0;
    for (uint32_t b = 0; b < nb; b++) {
        uint32_t t = vir::block_terminator(f, b);

        x.succ_off[b] = nsucc;
        if (t && vir::opcode_is_terminator(f->insns[t].op)) {
            vir::Insn in = f->insns[t];
            vir::OperandIterator it;
            uint32_t *p;

            vir::operand_iterator_init(&it, f, &in, true);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < nb)
                    x.succ[nsucc++] = *p;
        }
    }
    x.succ_off[nb] = nsucc;

    /* based on (6.3): slotaddr, then ptradd, select and block parameters to a fixed point */
    for (uint32_t i = 1; i < f->constant_count && i < ni; i++)
        if (f->insns[i].op == vir::VIR_OP_SLOTADDR && f->insns[i].a < n)
            x.base[static_cast<size_t>(i) * w + f->insns[i].a / 64] |=
                1ull << (f->insns[i].a % 64);
    do {
        changed = false;
        for (uint32_t i = f->constant_count; i < ni; i++) {
            vir::Insn in = f->insns[i];
            vir::OperandIterator it;
            uint32_t *p, out;

            if (vir::opcode_is_constant(in.op))
                continue;
            vir::operand_iterator_init(&it, f, &in, false);
            while ((p = vir::operand_iterator_next(&it))) {
                if (*p >= ni ||
                    !slot_colour_any(&x.base[static_cast<size_t>(*p) * w], w))
                    continue;
                if (vir::verify_exposure_use(
                        f, &in, i, slot_colour_position(f, &in, &it, p),
                        &out) == vir::VIR_VERIFY_EXPOSURE_FLOW &&
                    out < ni &&
                    slot_colour_or(&x.base[static_cast<size_t>(out) * w],
                                   &x.base[static_cast<size_t>(*p) * w], w))
                    changed = true;
            }
        }
    } while (changed);

    /* exposure and accesses: every non-derivation use is an access */
    for (uint32_t s = 0; s < n; s++)
        if ((f->slot[s].flags &
             (vir::VIR_SLOT_FLAG_PARAM | vir::VIR_SLOT_FLAG_EXPOSED)) ||
            (apart && apart[s]))
            x.excluded[s / 64] |= 1ull << (s % 64);
    for (uint32_t i = f->constant_count; i < ni; i++) {
        vir::Insn in = f->insns[i];
        vir::OperandIterator it;
        uint32_t *p, out;

        if (vir::opcode_is_constant(in.op))
            continue;
        vir::operand_iterator_init(&it, f, &in, false);
        while ((p = vir::operand_iterator_next(&it))) {
            const uint64_t *m;
            int kind;

            if (*p >= ni)
                continue;
            m = &x.base[static_cast<size_t>(*p) * w];
            if (!slot_colour_any(m, w))
                continue;
            kind = vir::verify_exposure_use(
                f, &in, i, slot_colour_position(f, &in, &it, p), &out);
            if (kind == vir::VIR_VERIFY_EXPOSURE_SINK)
                slot_colour_or(x.excluded, m, w);
            if (kind != vir::VIR_VERIFY_EXPOSURE_FLOW)
                slot_colour_or(&x.access[static_cast<size_t>(i) * w], m, w);
        }
    }

    /* reached by an access (forward) and followed by one (backward) */
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count && i < ni;
             i++) {
            slot_colour_or(&x.reach_out[static_cast<size_t>(b) * w],
                           &x.access[static_cast<size_t>(i) * w], w);
            slot_colour_or(&x.live_in[static_cast<size_t>(b) * w],
                           &x.access[static_cast<size_t>(i) * w], w);
        }
    }
    /* forward in block order, backward in reverse: each pass meets most
       blocks after their predecessors (successors) changed */
    do {
        changed = false;
        for (uint32_t b = 0; b < nb; b++)
            for (uint32_t e = x.succ_off[b]; e < x.succ_off[b + 1]; e++) {
                uint32_t s = x.succ[e];

                if (slot_colour_or(&x.reach_in[static_cast<size_t>(s) * w],
                                   &x.reach_out[static_cast<size_t>(b) * w],
                                   w)) {
                    changed = true;
                    slot_colour_or(&x.reach_out[static_cast<size_t>(s) * w],
                                   &x.reach_in[static_cast<size_t>(s) * w], w);
                }
            }
    } while (changed);
    do {
        changed = false;
        for (uint32_t b = nb; b-- > 0;)
            for (uint32_t e = x.succ_off[b]; e < x.succ_off[b + 1]; e++) {
                uint32_t s = x.succ[e];

                if (slot_colour_or(&x.live_out[static_cast<size_t>(b) * w],
                                   &x.live_in[static_cast<size_t>(s) * w], w)) {
                    changed = true;
                    slot_colour_or(&x.live_in[static_cast<size_t>(b) * w],
                                   &x.live_out[static_cast<size_t>(b) * w], w);
                }
            }
    } while (changed);

    /* interference: the live set at each block entry and at each access */
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t count = k->insn_count;
        uint64_t *reach = x.group_mask;

        if (static_cast<uint64_t>(k->first) + count > ni)
            continue;
        if (count) {
            uint64_t *a = &x.after[static_cast<size_t>(count - 1) * w];

            memcpy(a, &x.live_out[static_cast<size_t>(b) * w], w * 8);
            for (uint32_t j = count - 1; j > 0; j--) {
                memcpy(&x.after[static_cast<size_t>(j - 1) * w],
                       &x.after[static_cast<size_t>(j) * w], w * 8);
                slot_colour_or(&x.after[static_cast<size_t>(j - 1) * w],
                               &x.access[static_cast<size_t>(k->first + j) * w],
                               w);
            }
        }
        memcpy(reach, &x.reach_in[static_cast<size_t>(b) * w], w * 8);
        for (uint32_t q = 0; q < w; q++)
            x.active[q] = reach[q] & x.live_in[static_cast<size_t>(b) * w + q];
        slot_colour_clique(&x, x.active, w);
        for (uint32_t j = 0; j < count; j++) {
            const uint64_t *acc =
                &x.access[static_cast<size_t>(k->first + j) * w];

            if (!slot_colour_any(acc, w))
                continue;
            for (uint32_t q = 0; q < w; q++)
                x.active[q] =
                    (reach[q] | acc[q]) &
                    (x.after[static_cast<size_t>(j) * w + q] | acc[q]);
            slot_colour_clique(&x, x.active, w);
            slot_colour_or(reach, acc, w);
        }
    }

    /* greedy: largest first, into the first group none of whose members it meets */
    {
        uint32_t m = 0;

        for (uint32_t s = 0; s < n; s++)
            if (!(x.excluded[s / 64] >> (s % 64) & 1))
                x.order[m++] = s;
        for (uint32_t i = 1; i < m; i++) {
            uint32_t s = x.order[i], j = i;

            while (j > 0 && f->slot[x.order[j - 1]].size < f->slot[s].size) {
                x.order[j] = x.order[j - 1];
                j--;
            }
            x.order[j] = s;
        }
        if (alone)
            for (uint32_t s = 0; s < n; s++)
                alone[s] =
                    static_cast<uint8_t>(x.excluded[s / 64] >> (s % 64) & 1);
        for (uint32_t s = 0; s < n; s++)
            if (x.excluded[s / 64] >> (s % 64) & 1) {
                group[s] = groups;
                group_size[groups] = f->slot[s].size;
                group_align[groups] = f->slot[s].align;
                x.sealed[groups / 64] |= 1ull << (groups % 64);
                groups++;
            }
        for (uint32_t i = 0; i < m; i++) {
            uint32_t s = x.order[i], g;
            const uint64_t *intf = &x.interfere[static_cast<size_t>(s) * w];

            for (g = 0; g < groups; g++) {
                const uint64_t *members =
                    &x.members[static_cast<size_t>(g) * w];
                bool clash = (x.sealed[g / 64] >> (g % 64) & 1) != 0;

                for (uint32_t q = 0; q < w && !clash; q++)
                    clash = (intf[q] & members[q]) != 0;
                if (!clash)
                    break;
            }
            if (g == groups) {
                group_size[g] = 0;
                group_align[g] = 1;
                groups++;
            }
            group[s] = g;
            x.members[static_cast<size_t>(g) * w + s / 64] |= 1ull << (s % 64);
            if (f->slot[s].size > group_size[g])
                group_size[g] = f->slot[s].size;
            if (f->slot[s].align > group_align[g])
                group_align[g] = f->slot[s].align;
        }
    }
    free(memory);
    free(lists);
    return groups;
}

} // namespace vir
