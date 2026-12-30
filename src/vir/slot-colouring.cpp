/*
 * slots_pack: stack colouring.  Slots whose lifetimes never overlap share
 * frame storage: each gets an offset in one piece of the frame, the lowest
 * where it meets none that it interferes with.
 *
 * A slot that is not exposed (6.4) is accessed only through pointers based on
 * it (6.3), and those uses are all visible: the operands of loads, stores,
 * memcpy, memset, atomics, va_start/va_arg, icmp and psub whose pointer is
 * based on the slot.  Its contents matter at a point only if an access
 * reaches the point and an access follows it, so the slot is live where
 * "some access reaches here" and "some access is reachable from here" both
 * hold (no lifetime markers: a loop keeps a slot it accesses live through
 * the whole loop).  Two slots that are live together interfere.
 *
 * An exposed slot may be accessed anywhere behind its first visible use, and
 * nowhere else.  It interferes with each slot that is used behind that, and
 * with each that is live there: the cases of a dispatcher share storage,
 * whatever functions their variables' addresses are given to.  Two exposed
 * slots at places that overlap (6.8) are never in use together.
 *
 * Incoming (param), caller-pinned (`apart`) slots, and exposed ones without
 * a visible use, keep their own storage.
 * The CFG includes invoke's edges to landing pads; a call that returns twice
 * is the caller's to see (it passes everything apart).
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <bit>
#include "vir-internal.h"
#include "vir/alias.h"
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
    uint64_t *excluded, *exposed, *active, *reached;
    uint64_t *used; /* the slots an instruction accesses */
    uint32_t *succ_off, *succ, *order;
    uint32_t *postorder; /* the blocks, each after its successors */
};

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
    if (x->op == vir::Op::Br)
        return static_cast<uint32_t>(p - &f->extra[x->c]);
    return it->pos;
}

/* every slot in m interferes with every other slot in m */
static void slot_colour_clique(SlotColourScratch *x, const uint64_t *m,
                               uint32_t w)
{
    for (uint32_t k = 0; k < w; k++)
        for (uint64_t bits = m[k]; bits; bits &= bits - 1) {
            uint32_t s = k * 64 + static_cast<uint32_t>(std::countr_zero(bits));

            slot_colour_or(&x->interfere[static_cast<size_t>(s) * w], m, w);
        }
}

/* the slots in `used`, at a point where one of them is accessed, interfere with
   every slot in `active` (the other direction: slot_colour_symmetric) */
static void slot_colour_access(SlotColourScratch *x, const uint64_t *used,
                               uint32_t w)
{
    for (uint32_t k = 0; k < w; k++)
        for (uint64_t bits = used[k]; bits; bits &= bits - 1) {
            uint32_t s = k * 64 + static_cast<uint32_t>(std::countr_zero(bits));

            slot_colour_or(&x->interfere[static_cast<size_t>(s) * w], x->active,
                           w);
        }
}

static void slot_colour_symmetric(SlotColourScratch *x, uint32_t n, uint32_t w)
{
    for (uint32_t s = 0; s < n; s++)
        for (uint32_t k = 0; k < w; k++)
            for (uint64_t bits = x->interfere[static_cast<size_t>(s) * w + k];
                 bits; bits &= bits - 1) {
                uint32_t t =
                    k * 64 + static_cast<uint32_t>(std::countr_zero(bits));

                x->interfere[static_cast<size_t>(t) * w + s / 64] |=
                    1ull << (s % 64);
            }
}

/* slots s and t may not be at one place */
static bool slot_colour_interfere(const SlotColourScratch *x,
                                  const vir::Function *f, uint32_t s,
                                  uint32_t t, uint32_t w)
{
    if (!(x->interfere[static_cast<size_t>(s) * w + t / 64] >> (t % 64) & 1))
        return false;
    const bool both_exposed = (x->exposed[s / 64] >> (s % 64) & 1) &&
                              (x->exposed[t / 64] >> (t % 64) & 1);
    return !both_exposed ||
           ((f->slot[s].flags | f->slot[t].flags) & vir::VirSlotFlagEarly) ||
           !vir::alias::slots_overlaid(f, s, t);
}

SlotsPacked slots_pack(vir::Function *f, const uint8_t *apart,
                       uint64_t *offsets, uint8_t *alone)
{
    uint32_t n = f->slot_count, nb = f->block_count, ni = f->insn_count,
             w = (n + 63) / 64, nsucc = 0, longest = 0;
    SlotsPacked packed;
    SlotColourScratch x = {};
    bool changed = false;
    uint64_t *memory = nullptr;
    uint32_t *lists = nullptr;
    size_t words = 0;

    memset(alone, 1, n);
    if (n < 2 || n > SLOT_COLOUR_MAX_SLOTS || !nb)
        return packed;
    for (uint32_t b = 0; b < nb; b++) {
        uint32_t t = vir::block_terminator(f, b);

        common::keep_max(longest, f->blocks[b].insn_count);
        if (t && vir::opcode_is_terminator(f->insns[t].op)) {
            vir::Insn in = f->insns[t];

            vir::OperandIterator it = vir::operand_iterator(f, &in, true);
            while (vir::operand_iterator_next(&it))
                nsucc++;
        }
    }
    // TODO: #2152 grows with instructions times slots: 256 MB for 1M and 1,024
    words = (static_cast<size_t>(ni) * 2 + static_cast<size_t>(nb) * 4 +
             static_cast<size_t>(n) + longest + 5) *
            w;
    memory = static_cast<uint64_t *>(calloc(words, sizeof(uint64_t)));
    lists = static_cast<uint32_t *>(
        calloc(static_cast<size_t>(nb) * 4 + 1 + nsucc + n, sizeof(uint32_t)));
    if (!memory || !lists) {
        free(memory);
        free(lists);
        return packed;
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
    x.exposed = x.excluded + w;
    x.active = x.exposed + w;
    x.reached = x.active + w; /* while walking a block */
    x.used = x.reached + w;
    x.succ_off = lists;
    x.succ = x.succ_off + nb + 1;
    x.order = x.succ + nsucc;
    x.postorder = x.order + n;

    /* successors */
    nsucc = 0;
    for (uint32_t b = 0; b < nb; b++) {
        uint32_t t = vir::block_terminator(f, b);

        x.succ_off[b] = nsucc;
        if (t && vir::opcode_is_terminator(f->insns[t].op)) {
            vir::Insn in = f->insns[t];
            uint32_t *p = nullptr;

            vir::OperandIterator it = vir::operand_iterator(f, &in, true);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < nb)
                    x.succ[nsucc++] = *p;
        }
    }
    x.succ_off[nb] = nsucc;
    vir::blocks_postorder(f, x.succ_off, x.succ, x.postorder, x.postorder + nb,
                          x.postorder + 2 * static_cast<size_t>(nb));

    /* based on (6.3): slotaddr, then ptradd, select and block parameters to a fixed point */
    for (uint32_t i = 1; i < f->constant_count && i < ni; i++)
        if (f->insns[i].op == vir::Op::Slotaddr && f->insns[i].a < n)
            x.base[static_cast<size_t>(i) * w + f->insns[i].a / 64] |=
                1ull << (f->insns[i].a % 64);
    do {
        changed = false;
        for (uint32_t i = f->constant_count; i < ni; i++) {
            vir::Insn in = f->insns[i];
            uint32_t *p = nullptr, out = 0;

            if (vir::opcode_is_constant(in.op))
                continue;
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while ((p = vir::operand_iterator_next(&it))) {
                if (*p >= ni ||
                    !slot_colour_any(&x.base[static_cast<size_t>(*p) * w], w))
                    continue;
                if (vir::verify_exposure_use(
                        f, &in, i, slot_colour_position(f, &in, &it, p),
                        &out) == vir::VirVerifyExposureFlow &&
                    out < ni &&
                    slot_colour_or(&x.base[static_cast<size_t>(out) * w],
                                   &x.base[static_cast<size_t>(*p) * w], w))
                    changed = true;
            }
        }
    } while (changed);

    /* exposure and accesses: every non-derivation use is an access */
    for (uint32_t s = 0; s < n; s++) {
        if ((f->slot[s].flags & vir::VirSlotFlagParam) || apart[s])
            x.excluded[s / 64] |= 1ull << (s % 64);
        if (f->slot[s].flags & vir::VirSlotFlagExposed)
            x.exposed[s / 64] |= 1ull << (s % 64);
    }
    for (uint32_t i = f->constant_count; i < ni; i++) {
        vir::Insn in = f->insns[i];
        uint32_t *p = nullptr, out = 0;

        if (vir::opcode_is_constant(in.op))
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while ((p = vir::operand_iterator_next(&it))) {
            const uint64_t *m = nullptr;
            int kind = 0;

            if (*p >= ni)
                continue;
            m = &x.base[static_cast<size_t>(*p) * w];
            if (!slot_colour_any(m, w))
                continue;
            kind = vir::verify_exposure_use(
                f, &in, i, slot_colour_position(f, &in, &it, p), &out);
            if (kind == vir::VirVerifyExposureSink)
                slot_colour_or(x.exposed, m, w);
            if (kind != vir::VirVerifyExposureFlow) {
                slot_colour_or(&x.access[static_cast<size_t>(i) * w], m, w);
                slot_colour_or(x.used, m, w);
            }
        }
    }
    /* (what uses it is not to be seen) */
    for (uint32_t k = 0; k < w; k++)
        x.excluded[k] |= x.exposed[k] & ~x.used[k];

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
    do {
        changed = false;
        for (uint32_t j = nb; j-- > 0;) {
            const uint32_t b = x.postorder[j];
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
        }
    } while (changed);
    do {
        changed = false;
        for (const uint32_t b : common::vspan(x.postorder, nb))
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
        uint64_t *reach = x.reached;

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
            x.active[q] = reach[q] & ~x.exposed[q] &
                          x.live_in[static_cast<size_t>(b) * w + q];
        slot_colour_clique(&x, x.active, w);
        for (uint32_t j = 0; j < count; j++) {
            const uint64_t *acc =
                &x.access[static_cast<size_t>(k->first + j) * w];

            if (!slot_colour_any(acc, w))
                continue;
            for (uint32_t q = 0; q < w; q++)
                x.active[q] =
                    (reach[q] | acc[q]) & ~x.exposed[q] &
                    (x.after[static_cast<size_t>(j) * w + q] | acc[q]);
            slot_colour_clique(&x, x.active, w);
            for (uint32_t q = 0; q < w; q++)
                x.active[q] |= (reach[q] | acc[q]) & x.exposed[q];
            slot_colour_access(&x, acc, w);
            slot_colour_or(reach, acc, w);
        }
    }

    slot_colour_symmetric(&x, n, w);

    /* greedy: largest first, at the lowest offset clear of those placed that it interferes with */
    uint32_t m = 0;
    for (uint32_t s = 0; s < n; s++)
        if (!(x.excluded[s / 64] >> (s % 64) & 1)) {
            x.order[m++] = s;
            alone[s] = 0;
        }
    std::sort(x.order, x.order + m, [f](uint32_t a, uint32_t b) {
        if (f->slot[a].size != f->slot[b].size)
            return f->slot[a].size > f->slot[b].size;
        return a < b;
    });
    /* x.order[0..i) is placed, by offset */
    for (uint32_t i = 0; i < m; i++) {
        const uint32_t s = x.order[i];
        const uint32_t align = std::max(f->slot[s].align, 1u);
        const uint64_t size = std::max<uint64_t>(f->slot[s].size, 1);
        uint64_t at = 0;
        for (uint32_t k = 0; k < i; k++) {
            const uint32_t t = x.order[k];
            if (!slot_colour_interfere(&x, f, s, t, w))
                continue;
            if (at + size <= offsets[t])
                break;
            common::keep_max(at, valign_up(offsets[t] + std::max<uint64_t>(
                                                            f->slot[t].size, 1),
                                           align));
        }
        offsets[s] = at;
        common::keep_max(packed.size, at + size);
        common::keep_max(packed.align, align);
        uint32_t k = i;
        for (; k > 0 && offsets[x.order[k - 1]] > at; k--)
            x.order[k] = x.order[k - 1];
        x.order[k] = s;
    }
    free(memory);
    free(lists);
    return packed;
}

} // namespace vir
