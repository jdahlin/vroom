/*
 * load-sink (from -O1; x86-64): a load that one instruction reads is moved to right in front of
 * it, where the lowering makes the two one instruction with a memory operand
 * (arch/x64/vir/folds.cpp), and where the loaded value is alive for one instruction instead of
 * from wherever the source evaluated it.
 *
 *     v1 = load v0;  v2 = load v9;  v3 = ...        v3 = ...
 *     v4 = x86 v1, v1, broadcastss            =>    v1 = load v0;  v4 = x86 v1, v1, broadcastss
 *     v5 = x86dot v3, v7, v4                        v5 = x86dot v3, v7, v4
 *
 * With it moves what stands between: an instruction of the target that has one operand (the
 * broadcast above), and the pointer addition that only this load reads.  Several operands of
 * one instruction are placed in the order it reads them, so the last is next to it.
 *
 * A constant vector that one instruction reads moves as such a load does.
 *
 * The reader is an instruction of the target or arithmetic on floats, in the load's block: what
 * the lowering folds loads into.  A volatile load stays, and so does one that would pass an
 * instruction that may write the bytes it reads: a call, an atomic, a store, except that a store
 * to a private slot (vir/alias.h) or to other bytes past the same pointer writes others.
 *
 * As LLVM's instruction selection, which folds a load into its one user when no chain is between
 * them.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* how many writes a load may pass: each is compared with it */
constexpr uint32_t LOAD_SINK_WRITES = 32;

struct LoadSink {
    vir::Function *f = nullptr;
    /* per value: the instruction it moves to, 0: none */
    uint32_t *reader = nullptr;
    const uint8_t *escaped = nullptr;
};

bool is_arithmetic(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::X86:
    case vir::Op::X86Dot:
        return true;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        return !vir::type_is_vector(in.type);
    default:
        return false;
    }
}

/* store w writes none of the bytes load v reads */
bool store_misses(const LoadSink &sink, const vir::Insn &load,
                  const vir::Insn &w)
{
    vir::alias::SlotRange read{}, written{};
    const vir::Function *f = sink.f;

    const bool reads_slot = vir::alias::slot_access(f, &load, &read);
    const bool writes_slot = vir::alias::slot_access(f, &w, &written);
    if (reads_slot && writes_slot)
        return !vir::alias::overlap(read, written);
    if (reads_slot)
        return !sink.escaped[read.slot];
    if (writes_slot)
        return !sink.escaped[written.slot];
    uint64_t load_offset = 0, store_offset = 0;
    if (vir::alias::without_constants(f, load.a, &load_offset) !=
        vir::alias::without_constants(f, w.a, &store_offset))
        return false;
    /* (modulo 2^64: each starts at or past the other's end) */
    return store_offset - load_offset >= vir::alias::access_bytes(f, &load) &&
           load_offset - store_offset >= vir::alias::access_bytes(f, &w);
}

/* nothing in instructions (v, to) writes what load v reads */
bool may_pass(const LoadSink &sink, uint32_t v, uint32_t to)
{
    const vir::Insn &load = sink.f->insns[v];
    uint32_t writes = 0;

    for (uint32_t i = v + 1; i < to; i++) {
        const vir::Insn &w = sink.f->insns[i];

        if (!vir::alias::may_write(w.op))
            continue;
        if (w.op != vir::Op::Store || (w.flags & vir::VirInsnFlagVol) ||
            ++writes > LOAD_SINK_WRITES || !store_misses(sink, load, w))
            return false;
    }
    return true;
}

/* the order a block takes: with an editor it is made, without one compared with the block's */
struct Placement {
    const LoadSink &sink;
    vir::Editor *ed = nullptr;
    uint32_t at = 0; /* the instruction that stands here in the block */
    bool differs = false;

    /* instruction v behind what moves to it */
    void place(uint32_t v)
    {
        vir::Insn in = sink.f->insns[v];
        vir::OperandIterator it{};
        uint32_t first = 0, last = 0;

        vir::operand_iterator_init(&it, sink.f, &in, false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            /* (what moves is read by an instruction of at most three operands: one read
               twice is placed once) */
            const uint32_t operand = *p;
            if (sink.reader[operand] == v && operand != first &&
                operand != last)
                place(operand);
            if (!first)
                first = operand;
            last = operand;
        }
        differs = differs || v != at;
        at++;
        if (ed)
            ed->copy(v);
    }
    void block(uint32_t begin, uint32_t end)
    {
        for (uint32_t v = begin; v < end; v++)
            if (!sink.reader[v])
                place(v);
    }
};

} // namespace

bool load_sink_run(vir::Function *f, vir::PassContext *ctx)
{
    /* per value: how many instructions read it (reader), and the last (user); then where it
       moves, and per value that moves the instruction that does not (root) */
    uint32_t *reader = f->scratch, *user = vir::context_get()->auxiliary;
    LoadSink sink{
        .f = f, .reader = reader, .escaped = vir::alias::slots_escaping(f)};

    for (uint32_t v = 0; v < f->insn_count; v++)
        reader[v] = user[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];

        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            vir::OperandIterator it{};

            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            for (const uint32_t *p = nullptr;
                 (p = vir::operand_iterator_next(&it));) {
                if (user[*p] != i)
                    reader[*p]++;
                user[*p] = i;
            }
        }
    }
    bool any = false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        const uint32_t end = block.first + block.insn_count;

        /* (backwards: a reader's own place is known first) */
        for (uint32_t v = end; v-- > block.first;) {
            const vir::Insn &in = f->insns[v];
            const uint32_t to = user[v];
            const bool alone = reader[v] == 1 && to > v && to < end;

            reader[v] = 0;
            user[v] = v;
            if (!alone)
                continue;
            const vir::Insn &reads = f->insns[to];
            const uint32_t root = user[to];
            if (in.op == vir::Op::Load) {
                if (!is_arithmetic(reads) || (in.flags & vir::VirInsnFlagVol) ||
                    !may_pass(sink, v, root))
                    continue;
            } else if ((in.op == vir::Op::X86 && in.a == in.b) ||
                       (in.op == vir::Op::Vsplat && in.a < f->constant_count)) {
                /* (a vector of constants is in memory too) */
                if (!is_arithmetic(reads))
                    continue;
            } else if (in.op != vir::Op::Ptradd || reads.op != vir::Op::Load ||
                       !reader[to]) {
                continue;
            }
            reader[v] = to;
            user[v] = root;
        }
    }
    for (uint32_t v = 0; v < f->constant_count; v++)
        reader[v] = 0;
    /* a target's instruction whose operand stays brings nothing; a block whose order is that
       already keeps it */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        const uint32_t end = block.first + block.insn_count;

        for (uint32_t v = block.first; v < end; v++)
            if (f->insns[v].op == vir::Op::X86 && !reader[f->insns[v].a])
                reader[v] = 0;
        Placement now{.sink = sink, .ed = nullptr, .at = block.first};
        now.block(block.first, end);
        any = any || now.differs;
        if (!now.differs)
            for (uint32_t v = block.first; v < end; v++)
                reader[v] = 0;
    }
    if (!any)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        bool moves = false;

        for (uint32_t v = old.first; v < end; v++)
            moves = moves || reader[v];
        if (!moves)
            continue;
        ed.block_restart(b);
        Placement made{.sink = sink, .ed = &ed, .at = old.first};
        made.block(old.first, end);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
