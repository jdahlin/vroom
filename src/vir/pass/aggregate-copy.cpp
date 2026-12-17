/*
 * aggregate-copy (doc/PLAN-vir-passes.md P7, the port of codegen/vir/aggregate-copy.cpp): copies
 * of records made unnecessary.  Along a straight line of blocks (each but the first the only
 * successor of the one before):
 *
 *   - a memcpy onto itself goes;
 *   - a temporary retargeted: `memcpy D, $S` where $S is only filled (and read) earlier on the
 *     line and then copied once: its accesses go to D, and the copy goes.  D is the function's
 *     result object (the caller guarantees nothing else names it; the function must not hand
 *     its address on either) or a local whose address goes nowhere, not touched between $S's
 *     first use and the copy;
 *   - a callee's memory result copied out (`call ... sret $S; memcpy D, $S`): the call writes D
 *     (the result object only when the function hands its address to nothing: the callee could
 *     read it through another argument after writing its own result);
 *   - a record zeroed and given at most four fields: a copy of it becomes the zero fill and the
 *     field stores at the copy's destination, and a word an ABI copy reads from it is the field
 *     value it holds (or 0).
 *
 * The analysis is the pre-IR's, run on f in place: an instruction that becomes another of the
 * same shape (a memset, an extension, a nop, an access at another address) is rewritten where it
 * is; the instructions made (addresses, constants, field stores) are appended outside every
 * block and attached before or after the instruction that needs them.  Then the blocks with
 * attachments are rebuilt on the editing layer (vir/edit.h), each made instruction inserted at
 * its place (with that instruction's source location), and the loads made values replaced.
 *
 * Whether a call returns twice is the compiler's answer (vir::SimplifyHost); without a host
 * (virtest) no call does.
 *
 * Scratch: thread-local arrays reserved once (MAP_NORESERVE).
 */
#include <array>
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::aggregate_copy
{

namespace
{

constexpr uint32_t NONE = 0xffffffffu;

struct RecordInit {
    uint32_t zero, count;
    std::array<uint32_t, 4> fields;
};

/* per slot: its uses as an operand, and whether one is other than an access's address */
struct SlotUses {
    uint32_t count;
    bool escaped;
};

struct State {
    uint32_t
        *forward; /* per value: the value that replaces it (itself if none) */
    uint32_t *before; /* per instruction: its first attachment in front, + 1 */
    uint32_t *after;  /* per instruction: its first attachment behind, + 1 */
    uint32_t *
        next; /* per made instruction: the next one attached to the same place, + 1 */
    uint32_t *last; /* per made instruction heading a list: the list's last */
    uint32_t *block_of; /* per instruction */
    uint8_t *rebuild;   /* per block */
    uint32_t *chain;    /* the straight line's blocks */
    SlotUses *uses;     /* per slot */
};

thread_local State state;

template <typename T> void reserve(T *&p, uint64_t n)
{
    if (!p)
        p = static_cast<T *>(port::vreserve(static_cast<size_t>(n) * sizeof(T),
                                            "vir: aggregate-copy"));
}

void state_reserve()
{
    reserve(state.forward, VIR_MAX_INS);
    reserve(state.before, VIR_MAX_INS);
    reserve(state.after, VIR_MAX_INS);
    reserve(state.next, VIR_MAX_INS);
    reserve(state.last, VIR_MAX_INS);
    reserve(state.block_of, VIR_MAX_INS);
    reserve(state.rebuild, VIR_MAX_BLK);
    reserve(state.chain, VIR_MAX_BLK);
    reserve(state.uses, VIR_MAX_SLOT);
}

struct Pass {
    vir::Function *f;
    const vir::SimplifyHost *host;
    uint32_t
        first_made; /* the first instruction made: those after are attached, in no block */
    bool uses_counted = false;
    bool result_escaped =
        false; /* the result object's address goes to more than accesses */
    bool failed = false;

    uint32_t resolve(uint32_t v) const
    {
        while (v < f->insn_count && state.forward[v] != v)
            v = state.forward[v];
        return v;
    }

    bool integer_constant(uint32_t v, int64_t *value) const
    {
        return vir::alias::integer_constant(f, resolve(v), value);
    }

    /* a new instruction outside every block, attached before (or after) instruction at */
    uint32_t make(vir::Insn y, uint32_t at, bool behind)
    {
        uint32_t v = f->insn_count;

        if (v >= VIR_MAX_INS) {
            failed = true;
            return 0;
        }
        f->insns[v] = y;
        f->insn_count = v + 1;
        state.forward[v] = v;
        state.before[v] = state.after[v] = state.next[v] = 0;
        uint32_t *head = &state.before[at];

        if (behind)
            head = &state.after[at];
        if (!*head) {
            *head = v + 1;
        } else {
            state.next[state.last[*head - 1]] = v + 1;
        }
        state.last[*head - 1] = v;
        state.rebuild[state.block_of[at]] = 1;
        return v;
    }

    uint32_t constant(int64_t value, uint32_t at, bool behind)
    {
        auto bits = static_cast<uint64_t>(value);

        return make(vir::Insn{.op = vir::Op::Iconst,
                              .type = vir::Type::I64,
                              .b = static_cast<uint32_t>(bits),
                              .c = static_cast<uint32_t>(bits >> 32)},
                    at, behind);
    }

    uint32_t slot_address(uint32_t slot, uint64_t offset, uint32_t at,
                          bool behind)
    {
        return make(vir::Insn{.op = vir::Op::Slotaddr,
                              .type = vir::Type::Ptr,
                              .a = slot,
                              .b = static_cast<uint32_t>(offset),
                              .c = static_cast<uint32_t>(offset >> 32)},
                    at, behind);
    }

    void nop(uint32_t q)
    {
        f->insns[q] = vir::Insn{.op = vir::Op::Nop};
    }
};

/* the instructions of block b the scan visits: its parameters and terminator are not (the
   pre-IR kept them apart) */
uint32_t body_first(const vir::Function *f, uint32_t b)
{
    return f->blocks[b].first + f->blocks[b].parameter_count;
}

uint32_t body_end(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t end = k->first + k->insn_count;

    if (end > body_first(f, b) &&
        vir::opcode_is_terminator(f->insns[end - 1].op))
        end--;
    return end;
}

/* Overwrite the copy at its program point.  All field values have already been evaluated,
 * including loads that might alias the destination. */
void record_copy_replace(Pass *pass, uint32_t q, const RecordInit *init)
{
    vir::Function *f = pass->f;
    vir::Insn copy = f->insns[q];

    f->insns[q] = vir::Insn{.op = vir::Op::Memset,
                            .type = vir::Type::Void,
                            .a = copy.a,
                            .b = f->insns[init->zero].b,
                            .c = copy.c};
    for (uint32_t i = 0; i < init->count; i++) {
        vir::Insn store = f->insns[init->fields[i]];
        uint32_t off = f->insns[store.a].b, addr = copy.a;
        vir::Insn dst = f->insns[copy.a];

        if (off && dst.op == vir::Op::Slotaddr) {
            uint64_t base = static_cast<uint64_t>(dst.c) << 32 | dst.b;

            addr = pass->slot_address(dst.a, base + off, q, true);
        } else if (off) {
            uint32_t displacement = pass->constant(off, q, true);

            addr = pass->make(vir::Insn{.op = vir::Op::Ptradd,
                                        .type = vir::Type::Ptr,
                                        .a = addr,
                                        .b = displacement},
                              q, true);
        }
        /* only the width transfers: the destination can be unaligned */
        pass->make(vir::Insn{.op = vir::Op::Store,
                             .type = vir::Type::Void,
                             .flags = static_cast<uint16_t>(
                                 VIR_INSN_FLAG_WIDTH_LOG2(store.flags)),
                             .a = addr,
                             .b = store.b},
                   q, true);
    }
}

/* ABI copies read whole words, including padding.  When the word comes from a real zero fill
 * plus one low field, its value is already a value. */
bool record_word_forward(Pass *pass, uint32_t q, uint32_t slot, int64_t size,
                         const RecordInit *init)
{
    vir::Function *f = pass->f;
    vir::Insn load = f->insns[q];
    vir::Insn address = f->insns[load.a];

    if (load.type != vir::Type::I64 ||
        VIR_INSN_FLAG_WIDTH_LOG2(load.flags) != 3 ||
        (load.flags & vir::VirInsnFlagVol) || address.op != vir::Op::Slotaddr ||
        address.a != slot || address.c ||
        (f->slot[slot].flags & vir::VirSlotFlagPinned) ||
        static_cast<int64_t>(address.b) + 8 > size)
        return false;
    uint32_t field = 0, width = 0;

    for (uint32_t i = 0; i < init->count; i++) {
        vir::Insn store = f->insns[init->fields[i]];
        uint32_t off = f->insns[store.a].b;
        uint32_t lg = VIR_INSN_FLAG_WIDTH_LOG2(store.flags);

        if (off >= address.b + 8 || off + (1u << lg) <= address.b)
            continue;
        if (off != address.b || (field && lg < width))
            return false;
        field = pass->resolve(store.b);
        width = lg;
    }
    if (!field) {
        state.forward[q] = pass->constant(0, q, false);
        return true;
    }
    vir::Type type = f->insns[field].type;

    if (width == 3 && type == vir::Type::Ptr)
        f->insns[q] =
            vir::Insn{.op = vir::Op::P2i, .type = vir::Type::I64, .a = field};
    else if (width == 3 && type == vir::Type::I64)
        state.forward[q] = field;
    else if (width < 3 && (type == vir::Type::I32 || type == vir::Type::I64))
        f->insns[q] = vir::Insn{.op = vir::Op::Ext,
                                .type = vir::Type::I64,
                                .flags = static_cast<uint16_t>(width),
                                .a = field};
    else
        return false;
    return true;
}

/* whether operand position pos of in is the address it accesses */
bool is_access_address(const vir::Insn &in, uint32_t pos)
{
    if (pos == 0)
        return in.op == vir::Op::Load || in.op == vir::Op::Store ||
               in.op == vir::Op::Memcpy || in.op == vir::Op::Memset;
    return pos == 1 && in.op == vir::Op::Memcpy;
}

/* whether value v is the result object's address, or a constant offset into it */
bool result_address(const Pass *pass, uint32_t v)
{
    const vir::Insn *in = &pass->f->insns[pass->resolve(v)];
    int64_t k = 0;

    while (in->op == vir::Op::Ptradd && pass->integer_constant(in->b, &k))
        in = &pass->f->insns[pass->resolve(in->a)];
    return in->op == vir::Op::Param && in->a == VIR_GROUP_RESULT;
}

/* A wrapper returning a callee's memory result can pass its own ABI result buffer.  Count uses
 * by slot, including call and edge arguments, so that no other reader can see the removed copy.
 * The result object's address is noted too: one passed to a call, a branch's argument, a select
 * is an alias the rewrites do not follow. */
void slot_operand_counts(Pass *pass)
{
    vir::Function *f = pass->f;
    bool returns_twice = false;

    for (uint32_t s = 0; s < f->slot_count; s++)
        state.uses[s] = SlotUses{.count = 0, .escaped = false};
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            vir::Insn *in = &f->insns[q];
            vir::OperandIterator it;
            const uint32_t *p = nullptr;

            if (state.forward[q] != q || in->op == vir::Op::Nop)
                continue;
            if ((in->op == vir::Op::Call || in->op == vir::Op::Invoke) &&
                pass->host && pass->host->returns_twice &&
                pass->host->returns_twice(pass->host->host,
                                          &f->insns[pass->resolve(in->a)]))
                returns_twice = true;
            vir::operand_iterator_init(&it, f, in, false);
            while ((p = vir::operand_iterator_next(&it))) {
                if (*p >= f->insn_count)
                    continue;
                const vir::Insn *value = &f->insns[pass->resolve(*p)];
                int64_t displacement = 0;

                if (in->op != vir::Op::Ret && !is_access_address(*in, it.pos) &&
                    !(in->op == vir::Op::Ptradd && it.pos == 0 &&
                      pass->integer_constant(in->b, &displacement)) &&
                    result_address(pass, *p))
                    pass->result_escaped = true;

                if (value->op != vir::Op::Slotaddr || value->a >= f->slot_count)
                    continue;
                SlotUses *slot = &state.uses[value->a];

                slot->count++;
                if (!is_access_address(*in, it.pos))
                    slot->escaped = true;
            }
        }
    }
    /* a nonlocal exit could expose an incompletely assigned local */
    if (returns_twice)
        for (uint32_t s = 0; s < f->slot_count; s++)
            state.uses[s].escaped = true;
    pass->uses_counted = true;
}

bool record_call_forward(Pass *pass, uint32_t call_id, uint32_t copy_id)
{
    vir::Function *f = pass->f;
    vir::Insn copy = f->insns[copy_id], call = f->insns[call_id];
    vir::Insn dst = f->insns[copy.a], src = f->insns[copy.b];
    bool returning = dst.op == vir::Op::Param && dst.a == VIR_GROUP_RESULT;

    if ((!returning && (dst.op != vir::Op::Slotaddr || dst.b || dst.c)) ||
        src.op != vir::Op::Slotaddr || src.b || src.c ||
        VIR_GROUP_KIND(f->extra[call.b + 1]) != vir::VirGroupSret ||
        pass->resolve(f->extra[call.c + 1]) != copy.b)
        return false;
    uint32_t callee = f->extra[call.b + 2];
    int64_t bytes = 0;

    /* (a copy of no bytes, as the text form's sret of unknown size, says nothing of the call) */
    if (!pass->integer_constant(copy.c, &bytes) || bytes <= 0 ||
        bytes != VIR_GROUP_SIZE(callee))
        return false;
    if (returning) {
        uint32_t result = f->extra[f->signature + 2];

        if (VIR_GROUP_SIZE(result) != bytes ||
            VIR_GROUP_ALIGN_LOG2(result) < VIR_GROUP_ALIGN_LOG2(callee))
            return false;
    } else if (dst.a == src.a ||
               f->slot[dst.a].size < static_cast<uint64_t>(bytes) ||
               f->slot[dst.a].align < (1u << VIR_GROUP_ALIGN_LOG2(callee))) {
        return false;
    }
    if (!pass->uses_counted)
        slot_operand_counts(pass);
    if (state.uses[src.a].count != 2 ||
        (!returning && state.uses[dst.a].escaped) ||
        (returning && pass->result_escaped))
        return false;
    if (!returning)
        state.uses[dst.a].escaped = true; /* now passed to a call */
    else
        pass->result_escaped = true; /* (so is the result object's address) */
    f->extra[call.c + 1] = copy.a;
    pass->nop(copy_id);
    return true;
}

/* A temporary retargeted: see the file's comment. */
struct Retarget {
    uint32_t slot;        /* $S */
    uint32_t to;          /* $T, or NONE for the result */
    uint32_t destination; /* D's value; the result object's for it */
    uint64_t base;        /* D's offset in $T or in the result */
    uint32_t align;       /* what D is known to be aligned to */
    bool pointer; /* D a pointer parameter: anything may name its bytes */
};

/* the slotaddr an operand is, else null */
const vir::Insn *retarget_address(const Pass *pass, uint32_t operand)
{
    const vir::Insn *a = &pass->f->insns[pass->resolve(operand)];

    if (a->op != vir::Op::Slotaddr)
        return nullptr;
    return a;
}

/* whether value points into D's object (the result, or $T), and where */
bool retarget_points_in(const Pass *pass, const Retarget *r, uint32_t value,
                        int64_t *offset)
{
    const vir::Insn *in = &pass->f->insns[pass->resolve(value)];

    *offset = 0;
    if (r->pointer)
        return false; /* (retarget_allowed lets nothing but private slots be touched) */
    if (r->to != NONE) {
        *offset =
            static_cast<int64_t>(static_cast<uint64_t>(in->c) << 32 | in->b);
        return in->op == vir::Op::Slotaddr && in->a == r->to;
    }
    while (in->op == vir::Op::Ptradd) {
        int64_t k = 0;

        if (!pass->integer_constant(in->b, &k))
            break;
        *offset += k;
        in = &pass->f->insns[pass->resolve(in->a)];
    }
    return in->op == vir::Op::Param && in->a == VIR_GROUP_RESULT;
}

/* whether instruction q, with an operand pointing at offset in D's object, leaves D's bytes
 * alone: an access beside them, or the address of one */
bool retarget_beside(const Pass *pass, const Retarget *r, uint32_t q,
                     bool address, int64_t offset, int64_t bytes)
{
    const vir::Insn *in = &pass->f->insns[q];
    int64_t size = 0, k = 0;

    if (!address)
        return false;
    if (in->op == vir::Op::Ptradd) /* (its uses are checked where they are) */
        return pass->integer_constant(in->b, &k);
    if (in->op == vir::Op::Load || in->op == vir::Op::Store)
        size = vir::alias::access_bytes(pass->f, in);
    else if ((in->op != vir::Op::Memcpy && in->op != vir::Op::Memset) ||
             !pass->integer_constant(in->c, &size))
        return false;
    return offset + size <= static_cast<int64_t>(r->base) ||
           offset >= static_cast<int64_t>(r->base) + bytes;
}

/* fn(v) for each instruction of the list starting at head + 1; false if fn said stop */
template <typename F> bool attachments_each(uint32_t head, F &fn)
{
    for (uint32_t v = head; v; v = state.next[v - 1])
        if (!fn(v - 1))
            return false;
    return true;
}

/* the instructions of the straight line, from its first block to the copy (exclusive), in
   program order with those attached (the field stores of a record copy made earlier, which
   the pre-IR had in its lists): fn(q) for each one not replaced; false if the copy was not
   reached or fn said stop */
template <typename F>
bool line_each(const Pass *pass, uint32_t count, uint32_t copy, F fn)
{
    const vir::Function *f = pass->f;

    for (uint32_t i = 0; i < count; i++) {
        uint32_t b = state.chain[i];

        for (uint32_t q = body_first(f, b); q < body_end(f, b); q++) {
            if (!attachments_each(state.before[q], fn))
                return false;
            if (q == copy)
                return true;
            if (state.forward[q] != q || f->insns[q].op == vir::Op::Nop)
                continue;
            if (!fn(q) || !attachments_each(state.after[q], fn))
                return false;
        }
    }
    return false;
}

/* whether instruction q touches no memory but that of slots whose address goes nowhere */
bool slots_only(const Pass *pass, uint32_t q)
{
    const vir::Insn &in = pass->f->insns[q];
    auto private_slot = [&](uint32_t operand) {
        const vir::Insn *at = retarget_address(pass, operand);
        return at && !state.uses[at->a].escaped;
    };

    switch (in.op) {
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Memset:
        return !(in.flags & vir::VirInsnFlagVol) && private_slot(in.a);
    case vir::Op::Memcpy:
        return !(in.flags & vir::VirInsnFlagVol) && private_slot(in.a) &&
               private_slot(in.b);
    default:
        /* (nor a read: a gather could read D's early bytes) */
        return !vir::alias::may_write(in.op) &&
               !(vir::opcode_info(in.op).effects & vir::VirEffectR);
    }
}

/* whether every use of $S is before the copy on its straight line, and such that D serves as
 * well; *references counts them */
bool retarget_allowed(Pass *pass, uint32_t count, uint32_t copy,
                      const Retarget *r, int64_t bytes, uint32_t *references)
{
    vir::Function *f = pass->f;
    bool started = false;
    uint64_t written =
        0; /* the bytes of $S below 64 stored so far on the line */

    *references = 0;
    return line_each(pass, count, copy, [&](uint32_t q) {
        vir::Insn *in = &f->insns[q];
        bool uses = false, destination = false, allowed = true;
        vir::OperandIterator it;
        const uint32_t *p = nullptr;

        vir::operand_iterator_init(&it, f, in, false);
        while ((p = vir::operand_iterator_next(&it))) {
            if (*p >= f->insn_count)
                continue;
            const vir::Insn *at = retarget_address(pass, *p);
            int64_t offset = 0;
            bool address =
                it.pos == 0 || (in->op == vir::Op::Memcpy && it.pos == 1);

            if (at && at->a == r->slot) {
                uses = true;
                (*references)++;
                /* (an instruction made here is no use the counts know: it would let a use
                   after the copy go unseen, and it is not retargeted) */
                if (q >= pass->first_made || it.pos != 0 ||
                    (in->flags & vir::VirInsnFlagVol) ||
                    (in->op != vir::Op::Load && in->op != vir::Op::Store &&
                     in->op != vir::Op::Memcpy && in->op != vir::Op::Memset)) {
                    allowed = false;
                } else {
                    uint64_t off = static_cast<uint64_t>(at->c) << 32 | at->b;
                    int64_t len = 0;

                    if (in->op == vir::Op::Load || in->op == vir::Op::Store)
                        len = vir::alias::access_bytes(f, in);
                    else if (!pass->integer_constant(in->c, &len) || len < 0)
                        allowed = false;
                    uint64_t span = 0;

                    if (allowed && off < 64 && len < 64 &&
                        off + static_cast<uint64_t>(len) <= 64)
                        span = ((1ull << len) - 1) << off;
                    /* a load reads what this trip stored on the line: one before every store
                       (a loop's previous trip) would read D instead */
                    if (in->op == vir::Op::Load &&
                        (!span || (written & span) != span))
                        allowed = false;
                    else if (in->op != vir::Op::Load)
                        written |= span;
                    if (static_cast<uint64_t>(bytes) < f->slot[r->slot].size &&
                        off + static_cast<uint64_t>(len) >
                            static_cast<uint64_t>(bytes))
                        allowed = false;
                }
            } else if (retarget_points_in(pass, r, *p, &offset) &&
                       !retarget_beside(pass, r, q, address, offset, bytes)) {
                destination = true;
            }
        }
        if (!allowed)
            return false;
        started = started || uses;
        /* D written early: nothing in between may read or write what it points to */
        if (started && r->pointer && !slots_only(pass, q))
            return false;
        return !(started && destination);
    });
}

/* the largest power of two dividing x (x not 0) */
uint32_t low_bit_log2(uint64_t x)
{
    uint32_t n = 0;

    while (!(x & 1)) {
        x >>= 1;
        n++;
    }
    return n;
}

bool temporary_retarget(Pass *pass, uint32_t count, uint32_t copy)
{
    vir::Function *f = pass->f;
    vir::Insn in = f->insns[copy];
    uint32_t to = pass->resolve(in.a);
    vir::Insn dst = f->insns[to];
    const vir::Insn *source = retarget_address(pass, in.b);
    int64_t bytes = 0;

    if (!source || source->b || source->c ||
        !pass->integer_constant(in.c, &bytes) || bytes <= 0 ||
        static_cast<uint64_t>(bytes) > f->slot[source->a].size ||
        state.uses[source->a].escaped ||
        (f->slot[source->a].flags & vir::VirSlotFlagPinned))
        return false; /* (a pinned slot keeps its stores: SPEC-vir 6.4a) */
    Retarget r = {.slot = source->a,
                  .to = NONE,
                  .destination = to,
                  .base = 0,
                  .align = 1,
                  .pointer = false};

    if (dst.op == vir::Op::Slotaddr) {
        r.to = dst.a;
        r.base = static_cast<uint64_t>(dst.c) << 32 | dst.b;
        r.align = f->slot[r.to].align;
        if (r.to == r.slot || state.uses[r.to].escaped ||
            (f->slot[r.to].flags & vir::VirSlotFlagPinned))
            return false;
    } else {
        /* the result object, or at a constant offset in it */
        int64_t offset = 0;

        if (dst.op == vir::Op::Ptradd) {
            if (!pass->integer_constant(dst.b, &offset) || offset < 0)
                return false;
            r.destination = pass->resolve(dst.a);
            dst = f->insns[r.destination];
        }
        r.base = static_cast<uint64_t>(offset);
        if (dst.op == vir::Op::Param && dst.a != VIR_GROUP_RESULT && !offset &&
            dst.type == vir::Type::Ptr) {
            /* a pointer parameter: defined before every use of $S */
            r.pointer = true;
        } else if (dst.op != vir::Op::Param || dst.a != VIR_GROUP_RESULT ||
                   pass->result_escaped) {
            return false;
        }
    }
    if (r.to == NONE && !r.pointer) {
        auto offset = static_cast<int64_t>(r.base);
        uint32_t result = f->extra[f->signature + 2];

        int64_t size = VIR_GROUP_SIZE(result);

        /* (offset + bytes could overflow) */
        if (bytes > size || offset > size - bytes)
            return false;
        r.base = static_cast<uint64_t>(offset);
        r.align = 1u << VIR_GROUP_ALIGN_LOG2(result);
    }
    if (r.base)
        r.align =
            static_cast<uint32_t>((r.base | r.align) & -(r.base | r.align));
    uint32_t references = 0;

    if (!retarget_allowed(pass, count, copy, &r, bytes, &references) ||
        references + 1 != state.uses[r.slot].count)
        return false;
    line_each(pass, count, copy, [&](uint32_t q) {
        vir::Op op = f->insns[q].op;

        /* (only these have an address in .a) */
        if (op != vir::Op::Load && op != vir::Op::Store &&
            op != vir::Op::Memcpy && op != vir::Op::Memset)
            return true;
        const vir::Insn *at = retarget_address(pass, f->insns[q].a);

        /* (retarget_allowed refused an attached instruction that uses $S) */
        if (!at || at->a != r.slot || q >= pass->first_made)
            return true;
        uint64_t offset = static_cast<uint64_t>(at->c) << 32 | at->b;
        uint32_t address = r.destination;
        uint64_t known = offset | r.align;
        /* the access claims no more alignment than its new address has */
        uint32_t limit = low_bit_log2(known);
        vir::Insn *access = &f->insns[q];

        if (VIR_INSN_FLAG_ALIGN_LOG2(access->flags) > limit)
            access->flags = static_cast<uint16_t>(
                (access->flags & ~(15u << 4)) | limit << 4);
        offset += r.base;
        if (r.to != NONE) {
            address = pass->slot_address(r.to, offset, q, false);
            state.uses[r.to].count++;
        } else if (offset) {
            uint32_t displacement =
                pass->constant(static_cast<int64_t>(offset), q, false);

            address = pass->make(vir::Insn{.op = vir::Op::Ptradd,
                                           .type = vir::Type::Ptr,
                                           .a = address,
                                           .b = displacement},
                                 q, false);
        }
        f->insns[q].a = address;
        /* (D is read with its own tags: $S's would claim its bytes are another object's,
           SPEC-vir 7.2) */
        if (op == vir::Op::Load)
            f->insns[q].b = 0;
        else if (op == vir::Op::Store)
            f->insns[q].c = 0;
        return true;
    });
    state.uses[r.slot].count = 0;
    if (r.to != NONE) { /* (the copy's own) */
        state.uses[r.to].count--;
        f->slot[r.to].flags |= vir::VirSlotFlagEarly;
    }
    pass->nop(copy);
    return true;
}

/* whether f has a memcpy or memset: nothing here applies without one */
bool has_copy_or_fill(const vir::Function *f)
{
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Memcpy ||
            f->insns[i].op == vir::Op::Memset)
            return true;
    return false;
}

/* the scan's state along a straight line */
struct Scan {
    RecordInit init = {.zero = 0, .count = 0, .fields = {}};
    uint32_t call = 0, slot = 0, chained = 0;
    int64_t size = 0;
    bool changed = false;
};

/* the scan of instruction q (in a block, or a field store a record copy made) */
void step(Pass *pass, Scan *scan, uint32_t q)
{
    vir::Function *f = pass->f;
    vir::Insn in = f->insns[q];
    int64_t k = 0;

    if (state.forward[q] != q || in.op == vir::Op::Nop)
        return;
    if (in.op == vir::Op::Memcpy && !in.flags &&
        pass->resolve(in.a) == pass->resolve(in.b)) { /* onto itself */
        pass->nop(q);
        scan->changed = true;
        return;
    }
    if (in.op == vir::Op::Memcpy && !in.flags &&
        f->insns[pass->resolve(in.b)].op == vir::Op::Slotaddr) {
        if (!pass->uses_counted)
            slot_operand_counts(pass);
        if (temporary_retarget(pass, scan->chained, q)) {
            scan->changed = true;
            scan->init.zero = 0;
            scan->call = 0;
            return;
        }
    }
    if (scan->call && in.op == vir::Op::Memcpy && !in.flags &&
        record_call_forward(pass, scan->call, q)) {
        scan->changed = true;
        scan->call = 0;
        return;
    }
    scan->call = 0;
    if (in.op == vir::Op::Call)
        scan->call = q;
    if (scan->init.zero && in.op == vir::Op::Load &&
        record_word_forward(pass, q, scan->slot, scan->size, &scan->init)) {
        scan->changed = true;
        return;
    }
    if (scan->init.zero && in.op == vir::Op::Memcpy && !in.flags &&
        in.b == f->insns[scan->init.zero].a &&
        pass->integer_constant(in.c, &k) && k == scan->size) {
        record_copy_replace(pass, q, &scan->init);
        scan->changed = true;
        in = f->insns[q];
    }
    vir::Insn address = {};

    if (in.a < f->insn_count)
        address = f->insns[in.a];
    if (in.op == vir::Op::Memset && !in.flags &&
        address.op == vir::Op::Slotaddr && !address.b && !address.c &&
        pass->integer_constant(in.b, &k) && k == 0 &&
        pass->integer_constant(in.c, &k) && k > 0 && k <= 128) {
        scan->slot = address.a;
        scan->size = k;
        scan->init.zero = q;
        scan->init.count = 0;
    } else if (scan->init.zero && in.op == vir::Op::Store &&
               !(in.flags & vir::VirInsnFlagVol) &&
               !vir::type_is_vector(f->insns[in.b].type) &&
               address.op == vir::Op::Slotaddr && address.a == scan->slot &&
               !address.c &&
               static_cast<int64_t>(address.b) +
                       (1 << VIR_INSN_FLAG_WIDTH_LOG2(in.flags)) <=
                   scan->size &&
               scan->init.count < 4) {
        scan->init.fields[scan->init.count++] = q;
    } else if (vir::opcode_info(in.op).effects &
               (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) {
        scan->init.zero = 0;
    }
}

/* the scan of the function; whether it changed something */
bool scan(Pass *pass)
{
    vir::Function *f = pass->f;
    Scan w;
    uint32_t successor = NONE;

    for (uint32_t b = 0; b < f->block_count && !pass->failed; b++) {
        if (b != successor || f->blocks[b].predecessor_count != 1) {
            w.init.zero = 0;
            w.call = 0;
            w.chained = 0;
        }
        state.chain[w.chained++] = b;
        for (uint32_t q = body_first(f, b); q < body_end(f, b) && !pass->failed;
             q++) {
            step(pass, &w, q);
            /* the field stores a record copy put behind q (the pre-IR's list had them next) */
            for (uint32_t v = state.after[q]; v && !pass->failed;
                 v = state.next[v - 1])
                if (f->insns[v - 1].op == vir::Op::Store)
                    step(pass, &w, v - 1);
        }
        uint32_t t = vir::block_terminator(f, b);

        successor = NONE;
        if (t && f->insns[t].op == vir::Op::Br)
            successor = f->insns[t].a;
    }
    return w.changed;
}

/* each made instruction of the list starting at head + 1, inserted at instruction at's place */
void attachments_insert(vir::Editor &ed, uint32_t head, uint32_t at)
{
    for (uint32_t v = head; v; v = state.next[v - 1])
        ed.replace(v - 1, ed.insert(ed.f->insns[v - 1], at));
}

} // namespace

} // namespace vir::aggregate_copy

namespace vir
{

namespace aggregate_copy
{

namespace
{

/* arm64 copies in 8-byte pairs at best, so 32 bytes split cost nothing; x86-64 copies 16 bytes
   at once (movups), so past 16 a split doubles the moves (suites: -O2 +486 instructions at 32) */
constexpr int64_t SPLIT_BYTES_MAX = 32;

int64_t split_bytes_max(const vir::Function *f)
{
    if (f->target == vir::Target::X8664linux)
        return 16;
    return SPLIT_BYTES_MAX;
}

bool copies_remove(vir::Function *f, vir::PassContext *ctx);

bool split_side(const vir::Function *f, uint32_t a)
{
    const vir::Insn &x = f->insns[a];
    return x.op == vir::Op::Slotaddr && x.a < f->slot_count &&
           !(f->slot[x.a].flags & vir::VirSlotFlagPinned);
}

/* a pinned slot (SPEC 6.4a: memory as the source wrote it) keeps the copy as it is */
bool pinned_side(const vir::Function *f, uint32_t a)
{
    const vir::Insn &x = f->insns[a];
    return x.op == vir::Op::Slotaddr && x.a < f->slot_count &&
           (f->slot[x.a].flags & vir::VirSlotFlagPinned);
}

/* a memcpy split into word accesses: a constant length of at most split_bytes_max, a slot on
   one side at least */
bool copy_splits(const vir::Function *f, const vir::Insn &in)
{
    int64_t length = 0;

    return in.op == vir::Op::Memcpy &&
           vir::alias::integer_constant(f, in.c, &length) && length > 0 &&
           length <= split_bytes_max(f) &&
           (split_side(f, in.a) || split_side(f, in.b)) &&
           !pinned_side(f, in.a) && !pinned_side(f, in.b);
}

/* the address k bytes past base, made at the end of the open block */
uint32_t address_past(vir::Editor &ed, uint32_t base, int64_t k, uint32_t at)
{
    const vir::Insn x = ed.f->insns[base];

    if (!k)
        return base;
    if (x.op == vir::Op::Slotaddr) {
        uint64_t offset =
            (static_cast<uint64_t>(x.c) << 32 | x.b) + static_cast<uint64_t>(k);
        return ed.insert(vir::Insn{.op = vir::Op::Slotaddr,
                                   .type = vir::Type::Ptr,
                                   .a = x.a,
                                   .b = static_cast<uint32_t>(offset),
                                   .c = static_cast<uint32_t>(offset >> 32)},
                         at);
    }
    uint32_t displacement = ed.insert(
        vir::Insn{.op = vir::Op::Iconst,
                  .type = vir::Type::I64,
                  .b = static_cast<uint32_t>(k),
                  .c = static_cast<uint32_t>(static_cast<uint64_t>(k) >> 32)},
        at);
    return ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                               .type = vir::Type::Ptr,
                               .a = base,
                               .b = displacement},
                     at);
}

/* memcpy q as a load and a store of each piece in turn, pieces of 8, 4, 2 and 1 bytes (a
   memcpy's two sides do not overlap, so each piece is read before any write reaches it) */
void copy_split(vir::Editor &ed, uint32_t q)
{
    const vir::Insn in = ed.f->insns[q];
    int64_t length = 0, offset = 0;

    vir::alias::integer_constant(ed.f, in.c, &length);
    while (offset < length) {
        uint32_t w = 3;
        while ((int64_t{1} << w) > length - offset)
            w--;
        uint32_t from = address_past(ed, ed.resolve(in.b), offset, q);
        uint32_t value = ed.insert(vir::Insn{.op = vir::Op::Load,
                                             .type = vir::Type::I64,
                                             .flags = static_cast<uint16_t>(w),
                                             .a = from},
                                   q);
        ed.insert(vir::Insn{.op = vir::Op::Store,
                            .type = vir::Type::Void,
                            .flags = static_cast<uint16_t>(w),
                            .a = address_past(ed, ed.resolve(in.a), offset, q),
                            .b = value},
                  q);
        offset += int64_t{1} << w;
    }
}

/* every memcpy copy_splits accepts, split (copy_split); whether one was */
bool copies_split(vir::Function *f, vir::PassContext *ctx)
{
    bool any = false;

    for (uint32_t v = f->constant_count; v < f->insn_count && !any; v++)
        any = copy_splits(f, f->insns[v]);
    if (!any)
        return false;
    vir::Editor ed(f);
    uint32_t nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t i = old.first; i < old.first + old.insn_count && !here;
             i++)
            here = copy_splits(f, f->insns[i]);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (copy_splits(f, f->insns[i])) {
                copy_split(ed, i);
                ctx->changes++;
            } else {
                ed.copy(i);
            }
        }
    }
    ed.finish();
    return true;
}

} // namespace

} // namespace aggregate_copy

/* the copies removed (copies_remove), then the small ones left split */
bool aggregate_copy_run(vir::Function *f, vir::PassContext *ctx)
{
    bool removed = vir::aggregate_copy::copies_remove(f, ctx);
    bool split = vir::aggregate_copy::copies_split(f, ctx);
    return removed || split;
}

namespace aggregate_copy
{

namespace
{

/* the rules of the file's comment */
bool copies_remove(vir::Function *f, vir::PassContext *ctx)
{

    if (!has_copy_or_fill(f) || !vir::cfg_build(f))
        return false;
    state_reserve();
    uint32_t n = f->insn_count, nb = f->block_count;

    for (uint32_t v = 0; v < n; v++) {
        state.forward[v] = v;
        state.before[v] = state.after[v] = 0;
        state.block_of[v] = NONE;
    }
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];

        state.rebuild[b] = 0;
        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            state.block_of[i] = b;
    }
    Pass pass{.f = f, .host = ctx->simplify_host, .first_made = n};

    if (!scan(&pass)) {
        f->insn_count = n; /* (nothing was made) */
        return false;
    }
    if (pass.failed) {
        vir::context_get()->fail = true;
        return true;
    }
    vir::Editor ed(f);

    /* the loads that became values go (before the rebuilt blocks are copied) */
    for (uint32_t v = 0; v < n; v++)
        if (state.forward[v] != v) {
            ed.replace(v, pass.resolve(v));
            pass.nop(v);
            ctx->changes++;
        }
    for (uint32_t b = 0; b < nb; b++) {
        if (!state.rebuild[b])
            continue;
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            attachments_insert(ed, state.before[i], i);
            if (f->insns[i].op != vir::Op::Nop)
                ed.copy(i);
            attachments_insert(ed, state.after[i], i);
        }
    }
    ctx->changes++;
    ed.finish();
    return true;
}

} // namespace

} // namespace aggregate_copy

} // namespace vir
