/*
 * state.cpp: the thread's arrays, how an allocation fails, and the operands of an instruction.
 */
#include <stdarg.h>
#include "state.h"

namespace vir
{

/* every operand of the function at once: three in an instruction, or a list */
constexpr size_t operands_most = size_t{4} * vir::MAX_INS + vir::MAX_EXTRA;
/* the loops that values are live around, a value at a time */
constexpr uint32_t ranges_most = uint32_t{1} << 27;

template <class T> static void reserve(T *&array, size_t count)
{
    array = static_cast<T *>(port::vreserve(count * sizeof(T), "vir: alloc"));
}

static void arrays_reserve(AllocArrays &x)
{
    constexpr size_t values = vir::MAX_INS, blocks = vir::MAX_BLK;

    for (uint32_t **array :
         {&x.nu,   &x.lend,   &x.endp,  &x.hint, &x.lastpos, &x.slot,
          &x.mark, &x.estamp, &x.dmark, &x.wi,   &x.wd,      &x.sst,
          &x.tmk,  &x.pool,   &x.send,  &x.wpar, &x.wslot,   &x.wlive,
          &x.wlst, &x.wnext,  &x.whead, &x.wcnt, &x.rhead,   &x.block_of})
        reserve(*array, values);
    for (uint8_t **array : {&x.reg, &x.vfl, &x.treg, &x.eloc, &x.sdef, &x.epst,
                            &x.ssz, &x.wbad, &x.wout, &x.wreg})
        reserve(*array, values);
    reserve(x.uw, values);
    reserve(x.nop, values);
    reserve(x.stk, operands_most);
    reserve(x.ostk, operands_most);
    reserve(x.opr, 2 * operands_most);
    for (uint32_t **array :
         {&x.lin_off, &x.lin_n, &x.bmark, &x.loop_walk, &x.loop_of, &x.lendpos,
          &x.lhead, &x.tend, &x.tendb, &x.tbeg, &x.tendi, &x.tendib, &x.ent_off,
          &x.ent_n, &x.end_off, &x.end_n})
        reserve(*array, blocks);
    reserve(x.soff, blocks + 1);
    reserve(x.apre, blocks + 1);
    reserve(x.boff, 2 * blocks + 2);
    reserve(x.lcall, blocks);
    reserve(x.inp, blocks);
    reserve(x.eff, blocks);
    /* (per class, and per register) */
    reserve(x.maxp, 2 * blocks);
    reserve(x.often_live, 2 * blocks);
    reserve(x.loop_fixed, 2 * blocks);
    reserve(x.loop_homes, 2 * blocks);
    reserve(x.loop_sole, blocks);
    reserve(x.pv, blocks * 256);
    reserve(x.pr, blocks * 256);
    reserve(x.ps, blocks * 256);
    for (uint32_t **array : {&x.succ, &x.eidx, &x.rq})
        reserve(*array, vir::MAX_EXTRA);
    reserve(x.edge, vir::MAX_EXTRA);
    reserve(x.pm, vir::MAX_EXTRA);
    reserve(x.edit, edits_most);
    reserve(x.move, edits_most);
    for (uint32_t **array : {&x.rnext, &x.rlo, &x.rhi, &x.rloop})
        reserve(*array, ranges_most);
    for (uint32_t **array : {&x.lcnt, &x.lcs, &x.ldm, &x.lds})
        reserve(*array, 256 + values);
}

AllocArrays *alloc_thread_arrays()
{
    static thread_local AllocArrays x;

    if (x.init)
        return &x;
    for (uint32_t i = 0; i < std::to_underlying(vir::Op::TargetFirst); i++) {
        auto op = static_cast<vir::Op>(i);
        const vir::OpcodeInfo *oi = &vir::opcode_info(op);
        uint8_t m = 0;

        if (oi->name)
            for (int k = 0; k < 3; k++)
                if ((oi->operand_kinds[static_cast<size_t>(k)] >=
                         vir::VirOperandKindT &&
                     oi->operand_kinds[static_cast<size_t>(k)] <=
                         vir::VirOperandKindBitc) ||
                    oi->operand_kinds[static_cast<size_t>(k)] ==
                        vir::VirOperandKindConstv)
                    m |= 1u << k;
        if (vir::op_is_call(op) || op == vir::Op::Ret || op == vir::Op::Br ||
            op == vir::Op::Asm || op == vir::Op::Asmgoto)
            m |= 8;
        x.vfm[i] = m;
    }
    arrays_reserve(x);
    x.init = true;
    return &x;
}

void alloc_value_blocks_build(vir::Allocator *a)
{
    const vir::Function *f = a->function;

    memset(ax.block_of, 0xff, static_cast<size_t>(f->insn_count) * 4);
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++)
            ax.block_of[f->blocks[b].first + i] = b;
}

VFORMAT(2, 3) bool alloc_failure_set(vir::Allocator *a, const char *fmt, ...)
{
    if (!a->failed) {
        va_list ap{};

        va_start(ap, fmt);
        vsnprintf(a->out->error_message.data(), sizeof(a->out->error_message),
                  fmt, ap);
        va_end(ap);
    }
    a->failed = true;
    return false;
}

/* the value operands of instruction i in vir_operand_iterator order, without `multi` ones; n */
uint32_t alloc_insn_operands(vir::Allocator *a, uint32_t i)
{
    vir::Insn in = a->function->insns[i];
    uint32_t *p = nullptr, n = 0;

    if (in.op < vir::Op::TargetFirst &&
        !(ax.vfm[std::to_underlying(in.op)] &
          8)) { /* the fields alone: no iterator */
        uint32_t m = ax.vfm[std::to_underlying(in.op)];
        const std::array<uint32_t, 3> fields = {in.a, in.b, in.c};

        for (uint32_t k = 0; k < fields.size(); k++)
            if ((m >> k & 1) &&
                a->function->insns[fields[k]].type != vir::Type::Multi)
                a->operands[n++] = fields[k];
        return n;
    }

    vir::OperandIterator it = vir::operand_iterator(a->function, &in, false);
    while ((p = vir::operand_iterator_next(&it))) {
        if (a->function->insns[*p].type == vir::Type::Multi)
            continue;
        if (n >= OPERANDS_MAX)
            return vir::alloc_failure_set(
                       a, "more than %u operands at instruction %u",
                       OPERANDS_MAX, i),
                   0;
        a->operands[n++] = *p;
    }
    return n;
}

} // namespace vir
