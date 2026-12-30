/*
 * WebAssembly lowering: which values stay on the operand stack.
 *
 * A value that one instruction of its own block reads, and that nothing in
 * between can change, has no local: it is computed where it is read, so a
 * tree of operations is code as LLVM's register stackification makes it.
 * A load moves down only past instructions that write no memory.
 *
 * wasm32.  A pointer is a 64-bit value in VIR and an i32 here: its local is
 * one, and what is computed for an address, for a narrow store or for a
 * 32-bit argument is computed in 32 bits (low_push), which has the low half
 * the 64-bit operations would give.
 */
module;

#include <stdint.h>

module codegen;

import :internal;
import :wasm_lowering;

extern "C++" {

namespace codegen::wasm
{

/* whether the value is a parameter of the function in one piece: it is read
   from there, nothing writes it */
bool is_parameter(const Lowering *lowering, const vir::Insn *in)
{
    if (in->op != vir::Op::Param || !vir::type_is_vector(in->type))
        return in->op == vir::Op::Param;
    const uint32_t *words =
        &lowering->function->extra[lowering->function->signature];
    return group_piece_letter(lowering, words + 3 + 2 * in->a, in->b) == 'v';
}

/* deeper trees go through a local: the lowering recurses */
static constexpr uint8_t tree_depth_maximum = 100;

/* a computation of its operands alone, or a load; its lowering reads each
   operand once and in full before anything else is written */
static bool is_computation(const Lowering *lowering, const vir::Insn *in)
{
    if (simd_reads_once(lowering, in) &&
        (vir::type_is_vector(in->type) || in->op == vir::Op::Vextract ||
         in->op == vir::Op::Vnarrow || in->op == vir::Op::Wasm))
        return true;
    if (vir::type_is_vector(in->type) && in->op != vir::Op::Load)
        return false;
    switch (in->op) {
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Rotl:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Clz:
    case vir::Op::Ctz:
    case vir::Op::Popcnt:
    case vir::Op::Ext:
    case vir::Op::Trunc:
    case vir::Op::Icmp:
    case vir::Op::Select:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
    case vir::Op::S2f:
    case vir::Op::U2f:
    case vir::Op::F2s:
    case vir::Op::F2u:
    case vir::Op::Bitcast:
    case vir::Op::Ptradd:
    case vir::Op::Psub:
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Tlsaddr:
        return true;
    case vir::Op::Fcmp: /* (the two that compare twice) */
        return (in->flags & 15) < 6;
    case vir::Op::Load:
        return !(in->flags & vir::VirInsnFlagVol);
    default:
        return false;
    }
}

/* whether the lowering of `in` reads each of its operands once */
static bool reads_once(const Lowering *lowering, const vir::Insn *in)
{
    const vir::Function *f = lowering->function;

    switch (in->op) {
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Memcpy:
    case vir::Op::Memset:
    case vir::Op::Call:
    case vir::Op::Invoke:
    case vir::Op::Br:
    case vir::Op::Brif:
        return true;
    case vir::Op::Ret: /* (several are stored one after the other) */
        return in->c && f->extra[in->c] == 1;
    default:
        return is_computation(lowering, in);
    }
}

/* whether a load may not move past `in` */
static bool orders_memory(const Lowering *lowering, const vir::Insn *in)
{
    switch (in->op) {
    case vir::Op::Param:
    case vir::Op::Bparam:
    case vir::Op::Proj:
    case vir::Op::Nop:
        return false;
    default:
        return !is_computation(lowering, in);
    }
}

static bool type_is_scalar(const Lowering *lowering, vir::Type type)
{
    return type_letter(lowering, type) != 0;
}

void expressions_find(Lowering *lowering)
{
    vir::Function *f = lowering->function;
    common::vector<uint32_t> reader;
    common::vector<uint8_t> depth;
    constexpr uint32_t several = UINT32_MAX - 1, never = UINT32_MAX,
                       everywhere = UINT32_MAX;

    lowering->place.resize(f->insn_count);
    for (uint32_t v = 0; v < f->insn_count; v++)
        lowering->place[v] = v;
    lowering->read_once.assign(f->insn_count, 0);
    if (lowering->setjmp_count)
        return;
    reader.assign(f->insn_count, never);
    depth.assign(f->insn_count, 0);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];

        for (uint32_t v = block->first; v < block->first + block->insn_count;
             v++) {
            vir::OperandIterator it{};
            const vir::Insn *in = &f->insns[v];
            const bool calls =
                in->op == vir::Op::Call || in->op == vir::Op::Invoke;
            bool scalar = !type_is_wide(lowering, in->type);

            if (in->op == vir::Op::Store)
                scalar = !vector_is_wide(lowering, f->insns[in->b].type);
            const bool once = reads_once(lowering, in) && (scalar || calls);
            it = vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *operand = vir::operand_iterator_next(&it)) {
                if (*operand >= f->insn_count)
                    continue;
                uint32_t *known = &reader[*operand];
                /* (an operator of one operand has it twice) */
                if (*known == v && in->op == vir::Op::Wasm &&
                    ::wasm::vector_operator_of(in->c).operands.size() < 2)
                    continue;
                /* (a vector may be passed as two words) */
                if (*known == never && once &&
                    !(calls && vir::type_is_vector(f->insns[*operand].type)))
                    *known = v;
                else
                    *known = several;
            }
        }
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *block = &f->blocks[b];
        const uint32_t end = block->first + block->insn_count;
        uint32_t barrier = end;

        for (uint32_t v = end; v-- > block->first;) {
            const vir::Insn *in = &f->insns[v];
            const uint32_t next_barrier = barrier;

            if (orders_memory(lowering, in))
                barrier = v;
            /* (the low half of a parameter: no instruction, for any reader) */
            if ((in->op == vir::Op::Trunc || in->op == vir::Op::P2i ||
                 in->op == vir::Op::I2p) &&
                is_parameter(lowering, &f->insns[in->a]) &&
                !lowering->setjmp_count) {
                lowering->place[v] = everywhere;
                continue;
            }
            if (v < f->constant_count || !is_computation(lowering, in) ||
                !type_is_scalar(lowering, in->type) || reader[v] >= several ||
                reader[v] <= v || reader[v] >= end ||
                lowering->place[reader[v]] == everywhere)
                continue;
            if ((in->op == vir::Op::Bitcast &&
                 !type_is_scalar(lowering, f->insns[in->a].type)) ||
                (in->op == vir::Op::Load &&
                 lowering->place[reader[v]] > next_barrier) ||
                depth[reader[v]] >= tree_depth_maximum)
                continue;
            lowering->place[v] = lowering->place[reader[v]];
            depth[v] = static_cast<uint8_t>(depth[reader[v]] + 1);
        }
    }
    for (uint32_t v = 0; v < f->insn_count; v++)
        lowering->read_once[v] = static_cast<uint8_t>(reader[v] < several);
    reader.release();
    depth.release();
}

/* the constant `value` is, if it is one */
static bool constant_of(const Lowering *lowering, uint32_t value,
                        int64_t *constant)
{
    const vir::Insn *in = &lowering->function->insns[value];

    if (in->op != vir::Op::Iconst)
        return false;
    *constant =
        static_cast<int64_t>(in->b | static_cast<uint64_t>(in->c) << 32);
    return true;
}

/* how the value of 64 bits follows from its low half (Fit, a mask) */
uint8_t value_fit(const Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];
    constexpr uint8_t both = FitUnsigned | FitSigned;
    int64_t constant = 0;

    switch (in->op) {
    case vir::Op::Iconst: {
        uint8_t fit = FitNone;

        constant_of(lowering, value, &constant);
        if (constant >= 0 && constant <= UINT32_MAX)
            fit |= FitUnsigned;
        if (constant >= INT32_MIN && constant <= INT32_MAX)
            fit |= FitSigned;
        return fit;
    }
    case vir::Op::P2i:
        if (lowering->is_32)
            return FitUnsigned;
        return FitNone;
    case vir::Op::And:
        if (constant_of(lowering, in->b, &constant) && constant >= 0 &&
            constant <= INT32_MAX)
            return both;
        return FitNone;
    case vir::Op::Load:
    case vir::Op::Ext:
        if ((in->flags & 3) == 3)
            return FitNone;
        if (in->flags & vir::VirInsnFlagMs)
            return FitSigned;
        if ((in->flags & 3) < 2)
            return both;
        return FitUnsigned;
    default:
        return FitNone;
    }
}

void short_values_find(Lowering *lowering)
{
    vir::Function *f = lowering->function;
    static thread_local common::vector<uint32_t> low, all;

    lowering->short_fit.assign(f->insn_count, 0);
    if (!lowering->is_32)
        return;
    low.assign(f->insn_count, 0);
    all.assign(f->insn_count, 0);
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn *in = &f->insns[v];
        vir::OperandIterator it = vir::operand_iterator(f, in, false);
        const bool reads_low = in->op == vir::Op::I2p ||
                               in->op == vir::Op::Trunc ||
                               in->op == vir::Op::Ptradd;

        while (const uint32_t *operand = vir::operand_iterator_next(&it)) {
            if (*operand >= f->insn_count)
                continue;
            all[*operand]++;
            if (reads_low ||
                (in->op == vir::Op::Icmp && (value_fit(lowering, in->a) &
                                             value_fit(lowering, in->b)) != 0))
                low[*operand]++;
        }
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        if (f->insns[v].type == vir::Type::I64 && lowering->place[v] == v &&
            !is_parameter(lowering, &f->insns[v]) && low[v] * 2 >= all[v])
            lowering->short_fit[v] = value_fit(lowering, v);
}

/* the low half of instruction `in`'s value, computed in 32 bits; false:
   that takes more than the operands' low halves */
bool low_compute(Lowering *lowering, const vir::Insn *in)
{
    int64_t count = 0;
    const char *operation = nullptr;

    if (type_letter(lowering, in->type) != 'l')
        return false;
    switch (in->op) {
    case vir::Op::Ptradd:
    case vir::Op::Add:
        operation = "i32.add";
        break;
    case vir::Op::Psub:
    case vir::Op::Sub:
        operation = "i32.sub";
        break;
    case vir::Op::Mul:
        operation = "i32.mul";
        break;
    case vir::Op::And:
        operation = "i32.and";
        break;
    case vir::Op::Or:
        operation = "i32.or";
        break;
    case vir::Op::Xor:
        operation = "i32.xor";
        break;
    case vir::Op::Shl:
        if (!constant_of(lowering, in->b, &count) || count < 0 || count >= 32)
            return false;
        operation = "i32.shl";
        break;
    case vir::Op::P2i:
    case vir::Op::I2p:
        low_push(lowering, in->a);
        return true;
    case vir::Op::Ext: {
        const uint32_t bytes = 1u << (in->flags & 3);

        low_push(lowering, in->a);
        extend(lowering, 'i', bytes, (in->flags & vir::VirInsnFlagMs) != 0);
        return true;
    }
    case vir::Op::Select:
        low_push(lowering, in->b);
        low_push(lowering, in->c);
        condition_push(lowering, in->a);
        line(lowering, "i32.select");
        return true;
    case vir::Op::Load:
        load_lower(lowering, in, 'i');
        return true;
    case vir::Op::Tlsaddr:
        if (!lowering->is_32)
            return false;
        thread_local_push(lowering, in->a);
        return true;
    default:
        return false;
    }
    low_push(lowering, in->a);
    low_push(lowering, in->b);
    line(lowering, operation);
    return true;
}

void low_push(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];
    int64_t constant = 0;

    if (constant_of(lowering, value, &constant)) {
        integer_constant(lowering, 'i', constant);
        return;
    }
    if (type_letter(lowering, in->type) == 'i') {
        value_push(lowering, value);
        return;
    }
    if (lowering->place[value] != value) {
        const uint32_t outer = debug_row_enter(lowering, value);
        const bool is_done = low_compute(lowering, in);
        debug_row_leave(lowering, outer);
        if (is_done)
            return;
    }
    if (is_parameter(lowering, in)) {
        parameter_push(lowering, in, 'i');
        return;
    }
    if (((in->type == vir::Type::Ptr && lowering->is_32) ||
         lowering->short_fit[value]) &&
        lowering->locals[value] != UINT32_MAX) {
        local_get(lowering, value);
        return;
    }
    value_push(lowering, value);
    line(lowering, "i32.wrap_i64");
}

/* the address `value`, on the stack, less what is returned: a constant the
   access itself adds, without wrapping around, as the address space of
   WebAssembly does not.  A pointer the program has as such is in its object;
   one a pass computed may be below it, and below 0, but not by a constant
   the size of the page at 0 that has no object in it. */
uint32_t access_address_push(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    int64_t offset = 0;

    if (in->op == vir::Op::Slotaddr) {
        offset =
            static_cast<int64_t>(lowering->frame_bytes) +
            lowering->slot_offsets[in->a] +
            static_cast<int64_t>(in->b | static_cast<uint64_t>(in->c) << 32);
        if (offset >= 0 && offset <= INT32_MAX) {
            line_unsigned(lowering, "local.get", lowering->frame_local);
            return static_cast<uint32_t>(offset);
        }
    } else if (in->op == vir::Op::Ptradd && lowering->place[value] != value &&
               constant_of(lowering, in->b, &offset) && offset > 0 &&
               offset <= INT32_MAX) {
        constexpr int64_t empty_bytes = 1024; /* wasm-ld's --global-base */

        if (offset <= empty_bytes) {
            address_push(lowering, in->a);
            return static_cast<uint32_t>(offset);
        }
        switch (f->insns[in->a].op) {
        case vir::Op::Param:
        case vir::Op::Load:
        case vir::Op::Call:
        case vir::Op::Invoke:
        case vir::Op::Alloca:
        case vir::Op::Slotaddr:
            address_push(lowering, in->a);
            return static_cast<uint32_t>(offset);
        default:
            break;
        }
    }
    address_push(lowering, value);
    return 0;
}

} // namespace codegen::wasm

} // extern "C++"
