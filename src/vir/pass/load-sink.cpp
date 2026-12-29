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
 * broadcast above), and the pointer addition that only this load reads, with what makes it an
 * indexed address: the scaling of its index, the addition under a displacement.  Several operands of
 * one instruction are placed in the order it reads them, so the last is next to it.  But of the
 * two loads that `a[i] += b[i]` adds, a[i]'s is the last, though it is read first: load, addition
 * and store are then one instruction (Shootout/ary3).
 *
 * An operation whose operands trade places has the load second: the instruction writes over its
 * first operand, which is then a register that ends there, not a copy of it (`y[i] + a * x[i]`,
 * the loop of Linpack).
 *
 * A vector loaded in one type and read in another (a cast between) is loaded in that.
 *
 * A constant vector that one instruction reads moves as such a load does.
 *
 * The reader is an instruction of the target, or arithmetic, in the load's block: what the lowering
 * folds loads into.  Integer arithmetic has a load of its own width as its second operand (either
 * one, where they trade places), and a comparison either; a narrower load is an instruction anyway,
 * which may as well run early.  A volatile load stays, and so does one that would pass an
 * instruction that may write the bytes it reads: a call, an atomic, a store, except that a store
 * to a private slot (vir/alias.h) or to other bytes past the same pointer writes others.
 *
 * As LLVM's instruction selection, which folds a load into its one user when no chain is between
 * them.
 */
#include <bit>
#include <utility>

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
/* how far behind an operation the store of its result is looked for (its address is computed
   between), and how deep two addresses are compared */
constexpr uint32_t UPDATE_WINDOW = 6, ADDRESS_DEPTH = 6;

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
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fmin:
    case vir::Op::Fmax:
        return true;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return vir::type_is_vector(in.type);
    default:
        return false;
    }
}

/* `reads` is arithmetic on whole registers that can have load v, a number of its width, in memory:
   as its second operand, or either where they trade places */
bool is_integer_reader(const vir::Function *f, uint32_t v,
                       const vir::Insn &reads)
{
    const vir::Insn &load = f->insns[v];

    if ((load.type != vir::Type::I32 && load.type != vir::Type::I64) ||
        uint32_t{1} << VIR_INSN_FLAG_WIDTH_LOG2(load.flags) !=
            vir::type_size(load.type) ||
        reads.a == reads.b)
        return false;
    switch (reads.op) {
    case vir::Op::Add:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Mul:
    case vir::Op::Icmp:
        return true;
    case vir::Op::Sub:
        return reads.b == v;
    default:
        return false;
    }
}

/* the operands of `in` trade places */
bool commutes(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Add:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Fadd:
    case vir::Op::Fmul:
        return true;
    default:
        return false;
    }
}

/* v is folded into the address that `sum` makes: the index times 2, 4 or 8, or the indexed pointer
   that a displacement is added to */
bool is_part_of_address(const vir::Function *f, uint32_t v,
                        const vir::Insn &sum)
{
    const vir::Insn &in = f->insns[v];
    const vir::Insn &by = f->insns[in.b];

    if (sum.op != vir::Op::Ptradd)
        return false;
    if (in.op == vir::Op::Ptradd)
        return sum.a == v && sum.b < f->constant_count;
    if (sum.b != v || by.op != vir::Op::Iconst || by.c)
        return false;
    if (in.op == vir::Op::Shl)
        return by.b <= 3;
    return in.op == vir::Op::Mul && by.b <= 8 && std::has_single_bit(by.b);
}

/* in is a vector loaded as another type */
bool is_cast_load(const vir::Function *f, const vir::Insn &in)
{
    return in.op == vir::Op::Bitcast && vir::type_is_vector(in.type) &&
           f->insns[in.a].op == vir::Op::Load &&
           vir::type_is_vector(f->insns[in.a].type) &&
           !(f->insns[in.a].flags & vir::VirInsnFlagVol);
}

/* no pointer leads to the slot's bytes: not to it, nor to one overlaid with it (SPEC-vir.md 6.8) */
bool is_private(const LoadSink &sink, uint32_t slot)
{
    return !sink.escaped[slot] && sink.f->slot[slot].hint == INT64_MIN;
}

/* store w writes none of the bytes load v reads */
bool store_misses(const LoadSink &sink, const vir::Insn &load,
                  const vir::Insn &w)
{
    vir::alias::SlotRange read{}, written{};
    const vir::Function *f = sink.f;

    const bool reads_slot = vir::alias::slot_access(f, &load, &read);
    const bool writes_slot = vir::alias::slot_access(f, &w, &written);
    if (reads_slot && writes_slot && read.slot == written.slot)
        return !vir::alias::overlap(read, written);
    if (reads_slot && writes_slot)
        return !vir::alias::slots_overlaid(f, read.slot, written.slot);
    if (reads_slot)
        return is_private(sink, read.slot);
    if (writes_slot)
        return is_private(sink, written.slot);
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

/* x and y compute one address: the same value, or the same operations of the same operands */
bool is_same_address(const vir::Function *f, uint32_t x, uint32_t y,
                     uint32_t depth)
{
    if (x == y)
        return true;
    const vir::Insn &p = f->insns[x], &q = f->insns[y];
    if (!depth || x < f->constant_count || y < f->constant_count ||
        p.op != q.op || p.type != q.type || p.flags != q.flags)
        return false;
    if (p.op != vir::Op::Ptradd && p.op != vir::Op::Mul && p.op != vir::Op::Shl)
        return false;
    return is_same_address(f, p.a, q.a, depth - 1) &&
           is_same_address(f, p.b, q.b, depth - 1);
}

/* instruction v, before `end`, is an operation whose result goes where its first operand, a load,
   came from */
bool updates_first_operand(const vir::Function *f, uint32_t v, uint32_t end)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub &&
         in.op != vir::Op::And && in.op != vir::Op::Or &&
         in.op != vir::Op::Xor) ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        f->insns[in.a].op != vir::Op::Load)
        return false;
    for (uint32_t i = v + 1; i < end && i <= v + UPDATE_WINDOW; i++)
        if (f->insns[i].op == vir::Op::Store)
            return f->insns[i].b == v &&
                   is_same_address(f, f->insns[in.a].a, f->insns[i].a,
                                   ADDRESS_DEPTH);
    return false;
}

/* the order a block takes: with an editor it is made, without one compared with the block's */
struct Placement {
    const LoadSink &sink;
    vir::Editor *ed = nullptr;
    uint32_t at = 0;  /* the instruction that stands here in the block */
    uint32_t end = 0; /* behind the block */
    bool differs = false;

    /* cast v is a load of its type: the one of its operand, in front of it, is read no more */
    void load_as(uint32_t v) const
    {
        const vir::Insn &cast = sink.f->insns[v];
        vir::Insn load = sink.f->insns[cast.a];
        const uint32_t lane = vir::type_lane_size(cast.type);

        load.type = cast.type;
        load.a = ed->resolve(load.a);
        load.flags = static_cast<uint16_t>(
            (load.flags & ~3U) | static_cast<unsigned>(std::countr_zero(lane)));
        ed->replace(v, ed->insert(load, v));
    }
    /* instruction v behind what moves to it */
    void place(uint32_t v)
    {
        vir::Insn in = sink.f->insns[v];
        vir::OperandIterator it{};
        uint32_t first = 0, last = 0;

        const bool merges = sink.reader[v] && is_cast_load(sink.f, in);
        if (merges) /* (the load's address is what moves to it) */
            in = sink.f->insns[in.a];
        if (updates_first_operand(sink.f, v, end) && in.a != in.b &&
            sink.reader[in.a] == v && sink.reader[in.b] == v) {
            place(in.b);
            place(in.a);
            differs = true;
            at++;
            if (ed)
                ed->copy(v);
            return;
        }
        it = vir::operand_iterator(sink.f, &in, false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            /* (what moves is read by an instruction of at most three operands: one read
               twice is placed once) */
            const uint32_t operand = *p;
            if ((sink.reader[operand] == v ||
                 (merges && sink.reader[operand] == sink.f->insns[v].a)) &&
                operand != first && operand != last)
                place(operand);
            if (!first)
                first = operand;
            last = operand;
        }
        differs = differs || v != at || merges;
        at++;
        if (ed && merges)
            load_as(v);
        else if (ed)
            ed->copy(v);
    }
    void block(uint32_t begin, uint32_t behind)
    {
        end = behind;
        for (uint32_t v = begin; v < behind; v++)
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

            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
            for (const uint32_t *p = nullptr;
                 (p = vir::operand_iterator_next(&it));) {
                if (user[*p] != i)
                    reader[*p]++;
                user[*p] = i;
            }
        }
    }
    bool any = false, swapped = false;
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
                const bool cast = is_cast_load(f, reads) && reader[to];
                if ((!is_arithmetic(reads) && !cast &&
                     !is_integer_reader(f, v, reads)) ||
                    (in.flags & vir::VirInsnFlagVol) ||
                    !may_pass(sink, v, root))
                    continue;
                if (commutes(reads) && reads.a == v &&
                    reads.b >= f->constant_count &&
                    f->insns[reads.b].op != vir::Op::Load) {
                    std::swap(f->insns[to].a, f->insns[to].b);
                    ctx->changes++;
                    swapped = true;
                }
            } else if (is_cast_load(f, in) ||
                       (in.op == vir::Op::X86 && in.a == in.b) ||
                       in.op == vir::Op::Vconst ||
                       (in.op == vir::Op::Vsplat && in.a < f->constant_count)) {
                /* (a vector of constants is in memory too) */
                if (!is_arithmetic(reads))
                    continue;
            } else if (!reader[to] || ((in.op != vir::Op::Ptradd ||
                                        reads.op != vir::Op::Load) &&
                                       !is_part_of_address(f, v, reads))) {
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
            if ((f->insns[v].op == vir::Op::X86 ||
                 f->insns[v].op == vir::Op::Bitcast) &&
                !reader[f->insns[v].a])
                reader[v] = 0;
        Placement now{.sink = sink, .ed = nullptr, .at = block.first};
        now.block(block.first, end);
        any = any || now.differs;
        if (!now.differs)
            for (uint32_t v = block.first; v < end; v++)
                reader[v] = 0;
    }
    if (!any)
        return swapped;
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
