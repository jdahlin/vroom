/* x86-64 lowering of VIR: constants, memory operands and the folds into one instruction. */

#include <array>
#include "common/literal.h"
#include "lowering-internal.h"

VPRIV bool x64_vir_value_immediate(const vir::Function *f, uint32_t v,
                                   int64_t *value)
{
    const vir::Insn *i = &f->insns[v];
    if (i->op != vir::Op::Iconst)
        return false;
    int64_t k;
    if (i->type == vir::Type::I32) {
        k = static_cast<int64_t>(static_cast<int32_t>(i->b));
    } else {
        k = x64_vir_constant_bits(i);
    }
    if (k != static_cast<int32_t>(k))
        return false;
    *value = k;
    return true;
}

VPRIV bool x64_vir_memory_block_is_small(const vir::Function *f,
                                         const vir::Insn *i)
{
    const vir::Insn *count = &f->insns[i->c];
    if (count->op != vir::Op::Iconst || (i->flags & vir::VIR_INSN_FLAG_VOL))
        return false;
    auto n = static_cast<uint64_t>(x64_vir_constant_bits(count));
    if (i->op == vir::Op::Memcpy)
        return n <= 128;
    const vir::Insn *byte = &f->insns[i->b];
    return n <= 256 && byte->op == vir::Op::Iconst && !(byte->b & 255);
}

VPRIV bool x64_vir_value_is_supported(const vir::Function *f, uint32_t v)
{
    const vir::Insn *i = &f->insns[v];
    bool vec = vir::type_is_vector(i->type);
    switch (i->op) {
    case vir::Op::Bswap:
    case vir::Op::Crc32c64:
    case vir::Op::X86:
    case vir::Op::X86Gather:
    case vir::Op::X87:
        return true;
    case vir::Op::Acas:
    case vir::Op::Axadd:
    case vir::Op::
        Axchg: /* (narrower: the instruction at its width, then an extension) */
        return (1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags)) <=
               x64_vir_type_size(i->type);
    case vir::Op::Popcnt:
        return true; /* (the target's POPCNT: x64_vir_function_lower checks it) */
    case vir::Op::Ctz:
    case vir::Op::Clz:
        return (i->flags & vir::VIR_INSN_FLAG_NZ) != 0;
    case vir::Op::Proj:
    case vir::Op::Nop:
    case vir::Op::Bparam:
    case vir::Op::Param:
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Br:
    case vir::Op::Brif:
    case vir::Op::Ret:
    case vir::Op::Trap:
    case vir::Op::Debugtrap:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
    case vir::Op::Frameaddr:
    case vir::Op::Retaddr:
    case vir::Op::Setjmp:
    case vir::Op::Longjmp:
    case vir::Op::Barrier:
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
    case vir::Op::Prefetch:
    case vir::Op::VaStart:
    case vir::Op::Call:
    case vir::Op::Invoke:
    case vir::Op::Landingpad:
    case vir::Op::Ehtypeid:
    case vir::Op::Resume:
    case vir::Op::Memcpy:
    case vir::Op::Memset:
    case vir::Op::Ibr:
    case vir::Op::Switch:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Afence:
    case vir::Op::Ptradd:
    case vir::Op::Psub:
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Ext:
    case vir::Op::Trunc:
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
    case vir::Op::Select:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Bitcast:
    case vir::Op::S2f:
    case vir::Op::F2s:
    case vir::Op::Vfcmp:
    case vir::Op::Vbitsel:
    case vir::Op::X86Dot:
    case vir::Op::Vs2f:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Neg:
    case vir::Op::Not:
        return true;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::Smulhi:
    case vir::Op::Umulhi:
        return true;
    case vir::Op::U2f:
        return f->insns[i->a].type == vir::Type::I32 ||
               i->type == vir::Type::F64;
    case vir::Op::F2u:
        return i->type == vir::Type::I32;
    case vir::Op::Vicmp:
        return (i->type == vir::Type::I32x4 || i->type == vir::Type::I16x8) &&
               (i->flags & 15) < 10;
    case vir::Op::Mul:
        return !vec || i->type == vir::Type::I32x4;
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
        return true;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        return true;
    case vir::Op::Vinsert:
    case vir::Op::Vextract:
    case vir::Op::Vsplat:
    case vir::Op::Vseries:
    case vir::Op::Vrev:
    case vir::Op::Vreduce:
        return true;
    default:
        return false;
    }
}

/* Edits are sorted by instruction. A folded index must survive the intervening
 * reloads/rematerializations; memory consumers require no intervening edit. */
VPRIV bool x64_vir_fold_edits_check(x64_vir_context *L, uint32_t b,
                                    uint32_t pos, int keep)
{
    uint32_t lo =
                 L->allocation->block_offsets[L->function->block_count + 1 + b],
             hi =
                 L->allocation->block_offsets[L->function->block_count + 2 + b],
             end = hi;
    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;
        if (L->allocation->edit[m].pos < pos)
            lo = m + 1;
        else
            hi = m;
    }
    for (uint32_t k = lo; k < end && L->allocation->edit[k].pos == pos; k++) {
        const vir::Edit *edit = &L->allocation->edit[k];
        if (keep == X64_REGISTER_NONE ||
            (edit->kind != vir::VIR_EDIT_REMATERIALIZE &&
             edit->kind != vir::VIR_EDIT_RELOAD) ||
            x64_vir_register_number(edit->dst) == keep)
            return false;
    }
    return true;
}

/* The edits before instruction pos leave registers base and index alone: reloads and
 * rematerializations into other registers (a store's constant or spilled value) cannot change
 * an address that the consumer at pos reads from them. */
static bool x64_vir_edits_spare(x64_vir_context *L, uint32_t b, uint32_t pos,
                                int base, int index)
{
    uint32_t lo =
                 L->allocation->block_offsets[L->function->block_count + 1 + b],
             hi =
                 L->allocation->block_offsets[L->function->block_count + 2 + b],
             end = hi;
    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;
        if (L->allocation->edit[m].pos < pos)
            lo = m + 1;
        else
            hi = m;
    }
    for (uint32_t k = lo; k < end && L->allocation->edit[k].pos == pos; k++) {
        const vir::Edit *edit = &L->allocation->edit[k];
        int dst = x64_vir_register_number(edit->dst);

        if ((edit->kind != vir::VIR_EDIT_REMATERIALIZE &&
             edit->kind != vir::VIR_EDIT_RELOAD) ||
            dst == base || dst == index)
            return false;
    }
    return true;
}

static bool x64_vir_vector_commutes(const char *mnemonic)
{
    static const auto commutative = std::to_array<const char *const>(
        {"paddb", "paddw", "paddd", "paddq", "pand", "por", "pxor", "pmullw",
         "pminsw", "pmaxsw", "pmulhw", "pmulhuw", "pmaddwd", "addps", "addpd",
         "mulps", "mulpd"});

    for (const char *name : commutative)
        if (!strcmp(mnemonic, name))
            return true;
    return false;
}

/* A pointer addition with one use, the next instruction's load or store address: it becomes
 * that instruction's memory operand, base register and index as the lowering has them */
VPRIV bool x64_vir_memory_address_fold(x64_vir_context *L, uint32_t b,
                                       uint32_t v, int base, int index)
{
    return v + 1 < L->function->blocks[b].first +
                       L->function->blocks[b].insn_count &&
           L->uses[v] == 1 && L->allocation->slot[v] == VIR_BLOCK_NONE &&
           L->function->insns[v + 1].a == v &&
           (L->function->insns[v + 1].op == vir::Op::Load ||
            L->function->insns[v + 1].op == vir::Op::Store) &&
           x64_vir_edits_spare(L, b, v + 1, base, index);
}

/* Whether load v, of 32 or 64 bytes, can be the next instruction's memory
 * operand (VEX and EVEX ones need no alignment): its only use, as the second
 * source of a vector operation, or either when they trade places; or as
 * vpdpbusd's last.  Nothing between may move the address registers. */
VPRIV bool x64_vir_vector_load_fold(x64_vir_context *L, uint32_t b, uint32_t v,
                                    int base, int index)
{
    const vir::Function *f = L->function;
    const vir::Insn *load = &f->insns[v];

    if (vir::type_size(load->type) <= 16 ||
        (load->flags & vir::VIR_INSN_FLAG_VOL) ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        L->uses[v] != 1 || L->allocation->slot[v] != VIR_BLOCK_NONE ||
        !x64_vir_edits_spare(L, b, v + 1, base, index))
        return false;
    const vir::Insn *next = &f->insns[v + 1];

    /* (a 256-bit vpdpbusd is the zmm instruction, which would read 64) */
    if (next->op == vir::Op::X86Dot)
        return vir::type_size(load->type) == 64 && next->c == v &&
               next->a != v && next->b != v;
    if (next->op != vir::Op::X86 || next->type != load->type ||
        (next->c &
         (X64_X86_SHIFT | X64_X86_UNARY | X64_X86_IMMEDIATE | X64_X86_TABLE)))
        return false;
    const char *mnemonic = x64_x86_code_mnemonic(next->c);
    uint32_t count;

    /* (a compare on zmm goes through a mask; a shift's count is in xmm) */
    if (!strncmp(mnemonic, "pcmp", 4) ||
        x64_x86_shift_immediate_code(next->c, 0, &count) || next->a == next->b)
        return false;
    if (next->b == v)
        return true;
    return next->a == v && x64_vir_vector_commutes(mnemonic);
}

VPRIV bool x64_vir_memory_next_fold(x64_vir_context *L, uint32_t b, uint32_t v)
{
    return v + 1 < L->function->blocks[b].first +
                       L->function->blocks[b].insn_count &&
           L->uses[v] == 1 && L->allocation->slot[v] == VIR_BLOCK_NONE &&
           L->function->insns[v + 1].a == v &&
           (L->function->insns[v + 1].op == vir::Op::Load ||
            L->function->insns[v + 1].op == vir::Op::Store) &&
           x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE);
}

/* Integer-address form of the same single memory consumer. */
VPRIV bool x64_vir_memory_cast_fold(x64_vir_context *L, uint32_t b, uint32_t v)
{
    const vir::Function *f = L->function;
    return f->insns[v].op == vir::Op::Add &&
           f->insns[v].type == vir::Type::I64 && L->uses[v] == 1 &&
           L->allocation->slot[v] == VIR_BLOCK_NONE &&
           v + 2 < f->blocks[b].first + f->blocks[b].insn_count &&
           f->insns[v + 1].op == vir::Op::I2p && f->insns[v + 1].a == v &&
           x64_vir_memory_next_fold(L, b, v + 1) &&
           x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE);
}

/* Exact consecutive big-endian byte assembly, with no observable access or
 * allocator edit interleaved. Never widen beyond the bytes actually read. */
VPRIV unsigned x64_vir_word_read_match(x64_vir_context *L, uint32_t b,
                                       uint32_t v, uint32_t *end)
{
    unsigned width = vir::big_endian_read_match(
        L->function, L->uses, v,
        L->function->blocks[b].first + L->function->blocks[b].insn_count, end);
    if (!width)
        return 0;
    for (uint32_t k = v; k < *end; k++)
        if (L->allocation->slot[k] != VIR_BLOCK_NONE ||
            !x64_vir_fold_edits_check(L, b, k + 1, X64_REGISTER_NONE))
            return 0;
    return width;
}

/* An address private to one exact byte-assembly expression. */
VPRIV unsigned x64_vir_big_endian_address_match(x64_vir_context *L, uint32_t b,
                                                uint32_t v, uint32_t *end)
{
    const vir::Function *f = L->function;
    const vir::Insn *i = &f->insns[v];
    uint32_t ptr = v, load = v + 1;
    if (L->allocation->slot[v] != VIR_BLOCK_NONE)
        return 0;
    if (i->op == vir::Op::Add && i->type == vir::Type::I64) {
        if (L->uses[v] != 1 ||
            v + 2 >= f->blocks[b].first + f->blocks[b].insn_count ||
            f->insns[v + 1].op != vir::Op::I2p || f->insns[v + 1].a != v ||
            L->allocation->slot[v + 1] != VIR_BLOCK_NONE ||
            !x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE))
            return 0;
        ptr = v + 1;
        load = v + 2;
    } else if (i->op != vir::Op::Ptradd)
        return 0;
    if (load >= f->blocks[b].first + f->blocks[b].insn_count ||
        f->insns[load].a != ptr ||
        !x64_vir_fold_edits_check(L, b, load, X64_REGISTER_NONE))
        return 0;
    unsigned width = x64_vir_word_read_match(L, b, load, end);
    if (width && L->uses[ptr] == width) {
        return width;
    } else {
        return 0;
    }
}

VPRIV bool x64_vir_address_memory_fold(x64_vir_context *L, uint32_t b,
                                       uint32_t v)
{
    uint32_t end;
    return (L->function->insns[v].op == vir::Op::Ptradd &&
            x64_vir_memory_next_fold(L, b, v)) ||
           x64_vir_memory_cast_fold(L, b, v) ||
           x64_vir_big_endian_address_match(L, b, v, &end);
}

/* v is a non-negative value of at most `width` bytes: a zero-extended load of no more bytes, or
 * an `and` with a mask that small.  The low `width` bytes of its register are then the value
 * whatever the upper bits of that register are. */
VPRIV bool x64_vir_value_fits_unsigned(const vir::Function *f, uint32_t v,
                                       unsigned width)
{
    const vir::Insn *i = &f->insns[v];
    int64_t mask;

    if (i->op == vir::Op::Load)
        return !(i->flags & (vir::VIR_INSN_FLAG_MS | vir::VIR_INSN_FLAG_VOL)) &&
               (1u << VIR_INSN_FLAG_WIDTH_LOG2(i->flags)) <= width &&
               (i->type == vir::Type::I32 || i->type == vir::Type::I64);
    if (i->op == vir::Op::And && (x64_vir_value_immediate(f, i->b, &mask) ||
                                  x64_vir_value_immediate(f, i->a, &mask)))
        return mask >= 0 && mask < (INT64_C(1) << (width * 8));
    return false;
}

/* An IR i32 does not itself guarantee zero upper bits: parameters, calls,
 * signed narrow loads and identity truncations can retain arbitrary bits. */
VPRIV bool x64_vir_value_upper_half_is_clear(const vir::Function *f, uint32_t v)
{
    const vir::Insn *i = &f->insns[v];
    if (i->type != vir::Type::I32)
        return false;
    switch (i->op) {
    case vir::Op::Iconst:
        return !(i->b >> 31);
    case vir::Op::Trunc:
        return f->insns[i->a].op ==
               vir::Op::Crc32c64; /* CRC32Q clears the upper half. */
    case vir::Op::Load:
    case vir::Op::Ext:
        return !(i->flags & vir::VIR_INSN_FLAG_MS);
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
    case vir::Op::F2s:
    case vir::Op::F2u:
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::Smulhi:
    case vir::Op::Umulhi:
        return true;
    case vir::Op::Bitcast:
        return vir::register_class(f->insns[i->a].type);
    default:
        return false;
    }
}

/* Whether an i32 holder already has the physical sign extension required
 * by a signed index. A 4-byte spill reload destroys a negative sign extension. */
VPRIV bool x64_vir_value_is_sign_extended(x64_vir_context *L, uint32_t v)
{
    const vir::Insn *source = &L->function->insns[v];
    if (source->type != vir::Type::I32)
        return false;
    if ((source->op == vir::Op::Load || source->op == vir::Op::Ext) &&
        (source->flags & vir::VIR_INSN_FLAG_MS) &&
        VIR_INSN_FLAG_WIDTH_LOG2(source->flags) <= 2 &&
        L->allocation->slot[v] == VIR_BLOCK_NONE)
        return true;
    return x64_vir_value_upper_half_is_clear(L->function, v) &&
           !(vir::value_possible_bits(L->function, v, 8) >> 31);
}

/* Fold a frame operand into the memory record. Keeping it as a frame
 * reference lets frame layout select the base even for realigned locals. */
VPRIV codegen_lvalue x64_vir_memory_operand(x64_vir_context *L, uint32_t value,
                                            int reg)
{
    const vir::Insn *addr = &L->function->insns[value];
    if (x64_vir_is_frame_operand(L->function, value))
        return VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_FRAME,
                           .offset =
                               L->slot[addr->a] + x64_vir_constant_bits(addr));
    return VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                       .register_number = (uint8_t)(reg));
}

/* Small constant blocks do not need REP's fixed registers or their clobbers.
 * SSE2 handles complete 16-byte pieces; scalar tails never overread. */
VPRIV void x64_vir_memory_block_lower(x64_vir_context *L, const vir::Insn *i,
                                      int dst, int src)
{
    codegen_context *e = L->context;
    auto n =
        static_cast<uint64_t>(x64_vir_constant_bits(&L->function->insns[i->c]));
    bool copy = i->op == vir::Op::Memcpy;
    if (!copy) {
        if (n >= 16)
            x64_record_emit_three_registers(e, X64_OP_FXOR, 16, XMM0 + 14,
                                            XMM0 + 14, XMM0 + 14);
        if (n & 15)
            x64_record_emit_move_immediate(e, L->general_temporary, 0);
    }
    codegen_lvalue to = x64_vir_memory_operand(L, i->a, dst),
                   from = {.kind = 0};
    if (copy)
        from = x64_vir_memory_operand(L, i->b, src);
    for (uint64_t off = 0; off < n;) {
        unsigned width;
        if (n - off >= 16) {
            width = 16;
        } else if (n - off >= 8) {
            width = 8;
        } else if (n - off >= 4) {
            width = 4;
        } else if (n - off >= 2) {
            width = 2;
        } else {
            width = 1;
        }
        int scratch;
        if (width == 16) {
            scratch = XMM0 + 14;
        } else {
            scratch = L->general_temporary;
        }

        if (copy)
            x64_record_emit_memory(e, X64_OP_LD, static_cast<int>(width),
                                   scratch, &from, false);
        x64_record_emit_memory(e, X64_OP_ST, static_cast<int>(width), scratch,
                               &to, false);
        from.offset += width;
        to.offset += width;
        off += width;
    }
}

namespace codegen
{
/*
 * Whether load v, of 4 or 8 bytes, can be the memory operand of the next
 * instruction, an integer add, sub, and, or or xor: its only use, as the second
 * operand (either, where the operation commutes).  The result's register takes
 * the other operand first, so it must not be one the address reads.
 */
VPRIV bool x64_vir_load_op_fold(x64_vir_context *L, uint32_t b, uint32_t v,
                                int base, int index)
{
    const vir::Function *f = L->function;
    const vir::Insn *load = &f->insns[v];

    if (load->op != vir::Op::Load || (load->flags & vir::VIR_INSN_FLAG_VOL) ||
        (load->type != vir::Type::I32 && load->type != vir::Type::I64) ||
        (1 << VIR_INSN_FLAG_WIDTH_LOG2(load->flags)) !=
            x64_vir_type_size(load->type) ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        L->uses[v] != 1 || L->allocation->slot[v] != VIR_BLOCK_NONE ||
        !x64_vir_edits_spare(L, b, v + 1, base, index))
        return false;
    const vir::Insn *next = &f->insns[v + 1];

    if (next->type != load->type || next->a == next->b ||
        L->allocation->slot[v + 1] != VIR_BLOCK_NONE)
        return false;
    uint32_t other = next->a;

    if (other == v)
        other = next->b;
    if (f->insns[other].op == vir::Op::Iconst)
        return false;
    switch (next->op) {
    case vir::Op::Sub:
        return next->b == v;
    case vir::Op::Add:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return next->a == v || next->b == v;
    default:
        return false;
    }
}

/*
 * Whether the last record is an operation into reg whose flags answer what
 * `test reg, reg` would ask.  and, or and xor set every flag as the test does
 * (CF and OF 0); add and sub only the zero flag, enough for == 0 and != 0.  A
 * label or an allocator's move would be the last record.
 */
VPRIV bool x64_vir_flags_are_of_result(x64_vir_context *L, int reg, int size,
                                       bool zero_only)
{
    const codegen_context *e = L->context;

    if (!e->x64_context->record_count)
        return false;
    const record *last =
        &e->x64_context->records[e->x64_context->record_count - 1];

    if (last->registers[0] != reg || last->size != size)
        return false;
    switch (last->opcode) {
    case X64_OP_AND:
    case X64_OP_ANDI:
    case X64_OP_OR:
    case X64_OP_ORI:
    case X64_OP_XOR:
    case X64_OP_XORI:
        return true;
    case X64_OP_ADD:
    case X64_OP_SUB:
    case X64_OP_SUBI:
        return zero_only;
    default:
        return false;
    }
}
} // namespace codegen

VPRIV uint8_t x64_vir_condition_lower(x64_vir_context *L, uint32_t b,
                                      uint32_t v, uint32_t value, int reg)
{
    codegen_context *e = L->context;
    bool flags = L->compare_condition == value && L->compare_block == b &&
                 v == value + 1;
    uint8_t cc = X64_CONDITION_NE;
    if (flags) {
        for (uint32_t k = L->setcc_record + 1; k < e->x64_context->record_count;
             k++)
            if (x64_record_effects(e, &e->x64_context->records[k]).flags &
                (RECORD_EFFECT_WRITES_FLAGS | RECORD_EFFECT_BARRIER |
                 RECORD_EFFECT_CALL)) {
                flags = false;
                break;
            }
    }
    if (flags) {
        cc = e->x64_context->records[L->setcc_record].condition;
        if (L->uses[value] == 1 &&
            L->allocation->slot[value] == VIR_BLOCK_NONE) {
            memmove(&e->x64_context->records[L->setcc_record],
                    &e->x64_context->records[L->setcc_record + 1],
                    (e->x64_context->record_count - L->setcc_record - 1) *
                        sizeof(record));
            e->x64_context->record_count--;
        }
    } else {
        int size = x64_vir_type_size(L->function->insns[value].type);

        if (!codegen::x64_vir_flags_are_of_result(L, reg, size, true))
            x64_record_emit_three_registers(e, X64_OP_TEST, size,
                                            X64_REGISTER_NONE, reg, reg);
    }
    return cc;
}
