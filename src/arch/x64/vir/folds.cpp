/* x86-64 lowering of VIR: constants, memory operands and the folds into one instruction. */

#include "common/literal.h"
#include "lowering-internal.h"

VPRIV bool x64_vir_value_immediate(const vir::Function *f, uint32_t v,
                                   int64_t *value)
{
    const vir::Insn *i = &f->insns[v];
    if (i->op != vir::VIR_OP_ICONST)
        return false;
    int64_t k;
    if (i->type == vir::VIR_TYPE_I32) {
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
    if (count->op != vir::VIR_OP_ICONST || (i->flags & vir::VIR_INSN_FLAG_VOL))
        return false;
    uint64_t n = static_cast<uint64_t>(x64_vir_constant_bits(count));
    if (i->op == vir::VIR_OP_MEMCPY)
        return n <= 128;
    const vir::Insn *byte = &f->insns[i->b];
    return n <= 256 && byte->op == vir::VIR_OP_ICONST && !(byte->b & 255);
}

VPRIV bool x64_vir_value_is_supported(const vir::Function *f, uint32_t v)
{
    const vir::Insn *i = &f->insns[v];
    bool vec = vir::type_is_vector(i->type);
    switch (i->op) {
    case vir::VIR_OP_BSWAP:
    case vir::VIR_OP_CRC32C64:
    case vir::VIR_OP_X86:
    case vir::VIR_OP_X86_GATHER:
    case vir::VIR_OP_X87:
        return true;
    case vir::VIR_OP_ACAS:
    case vir::VIR_OP_AXADD:
    case vir::
        VIR_OP_AXCHG: /* (narrower: the instruction at its width, then an extension) */
        return (1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags)) <=
               x64_vir_type_size(i->type);
    case vir::VIR_OP_POPCNT:
        return true; /* (the target's POPCNT: x64_vir_function_lower checks it) */
    case vir::VIR_OP_CTZ:
    case vir::VIR_OP_CLZ:
        return (i->flags & vir::VIR_INSN_FLAG_NZ) != 0;
    case vir::VIR_OP_PROJ:
    case vir::VIR_OP_NOP:
    case vir::VIR_OP_BPARAM:
    case vir::VIR_OP_PARAM:
    case vir::VIR_OP_LOAD:
    case vir::VIR_OP_STORE:
    case vir::VIR_OP_BR:
    case vir::VIR_OP_BRIF:
    case vir::VIR_OP_RET:
    case vir::VIR_OP_TRAP:
    case vir::VIR_OP_DEBUGTRAP:
    case vir::VIR_OP_ALLOCA:
    case vir::VIR_OP_STACKSAVE:
    case vir::VIR_OP_STACKRESTORE:
    case vir::VIR_OP_FRAMEADDR:
    case vir::VIR_OP_RETADDR:
    case vir::VIR_OP_SETJMP:
    case vir::VIR_OP_LONGJMP:
    case vir::VIR_OP_BARRIER:
    case vir::VIR_OP_ASM:
    case vir::VIR_OP_ASMGOTO:
    case vir::VIR_OP_PREFETCH:
    case vir::VIR_OP_VA_START:
    case vir::VIR_OP_CALL:
    case vir::VIR_OP_INVOKE:
    case vir::VIR_OP_LANDINGPAD:
    case vir::VIR_OP_EHTYPEID:
    case vir::VIR_OP_RESUME:
    case vir::VIR_OP_MEMCPY:
    case vir::VIR_OP_MEMSET:
    case vir::VIR_OP_IBR:
    case vir::VIR_OP_SWITCH:
    case vir::VIR_OP_ALOAD:
    case vir::VIR_OP_ASTORE:
    case vir::VIR_OP_AFENCE:
    case vir::VIR_OP_PTRADD:
    case vir::VIR_OP_PSUB:
    case vir::VIR_OP_P2I:
    case vir::VIR_OP_I2P:
    case vir::VIR_OP_EXT:
    case vir::VIR_OP_TRUNC:
    case vir::VIR_OP_ICMP:
    case vir::VIR_OP_FCMP:
    case vir::VIR_OP_SELECT:
    case vir::VIR_OP_SHL:
    case vir::VIR_OP_LSHR:
    case vir::VIR_OP_ASHR:
    case vir::VIR_OP_BITCAST:
    case vir::VIR_OP_S2F:
    case vir::VIR_OP_F2S:
    case vir::VIR_OP_VFCMP:
    case vir::VIR_OP_VBITSEL:
    case vir::VIR_OP_X86_DOT:
    case vir::VIR_OP_VS2F:
    case vir::VIR_OP_FNEG:
    case vir::VIR_OP_FABS:
    case vir::VIR_OP_FSQRT:
    case vir::VIR_OP_NEG:
    case vir::VIR_OP_NOT:
        return true;
    case vir::VIR_OP_SDIV:
    case vir::VIR_OP_UDIV:
    case vir::VIR_OP_SREM:
    case vir::VIR_OP_UREM:
    case vir::VIR_OP_SMULHI:
    case vir::VIR_OP_UMULHI:
        return true;
    case vir::VIR_OP_U2F:
        return f->insns[i->a].type == vir::VIR_TYPE_I32 ||
               i->type == vir::VIR_TYPE_F64;
    case vir::VIR_OP_F2U:
        return i->type == vir::VIR_TYPE_I32;
    case vir::VIR_OP_VICMP:
        return i->type == vir::VIR_TYPE_I32X4 && (i->flags & 15) < 10;
    case vir::VIR_OP_MUL:
        return !vec || i->type == vir::VIR_TYPE_I32X4;
    case vir::VIR_OP_FEXT:
    case vir::VIR_OP_FTRUNC:
        return true;
    case vir::VIR_OP_ADD:
    case vir::VIR_OP_SUB:
    case vir::VIR_OP_AND:
    case vir::VIR_OP_OR:
    case vir::VIR_OP_XOR:
    case vir::VIR_OP_FADD:
    case vir::VIR_OP_FSUB:
    case vir::VIR_OP_FMUL:
    case vir::VIR_OP_FDIV:
        return true;
    case vir::VIR_OP_VINSERT:
    case vir::VIR_OP_VEXTRACT:
    case vir::VIR_OP_VSPLAT:
    case vir::VIR_OP_VSERIES:
    case vir::VIR_OP_VREV:
    case vir::VIR_OP_VREDUCE:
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
    static const char *const commutative[] = {
        "paddb",   "paddw",  "paddd",  "paddq",  "pand",   "por",
        "pxor",    "pmullw", "pminsw", "pmaxsw", "pmulhw", "pmulhuw",
        "pmaddwd", "addps",  "addpd",  "mulps",  "mulpd"};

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
           (L->function->insns[v + 1].op == vir::VIR_OP_LOAD ||
            L->function->insns[v + 1].op == vir::VIR_OP_STORE) &&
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
    if (next->op == vir::VIR_OP_X86_DOT)
        return vir::type_size(load->type) == 64 && next->c == v &&
               next->a != v && next->b != v;
    if (next->op != vir::VIR_OP_X86 || next->type != load->type ||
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
           (L->function->insns[v + 1].op == vir::VIR_OP_LOAD ||
            L->function->insns[v + 1].op == vir::VIR_OP_STORE) &&
           x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE);
}

/* Integer-address form of the same single memory consumer. */
VPRIV bool x64_vir_memory_cast_fold(x64_vir_context *L, uint32_t b, uint32_t v)
{
    const vir::Function *f = L->function;
    return f->insns[v].op == vir::VIR_OP_ADD &&
           f->insns[v].type == vir::VIR_TYPE_I64 && L->uses[v] == 1 &&
           L->allocation->slot[v] == VIR_BLOCK_NONE &&
           v + 2 < f->blocks[b].first + f->blocks[b].insn_count &&
           f->insns[v + 1].op == vir::VIR_OP_I2P && f->insns[v + 1].a == v &&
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
    if (i->op == vir::VIR_OP_ADD && i->type == vir::VIR_TYPE_I64) {
        if (L->uses[v] != 1 ||
            v + 2 >= f->blocks[b].first + f->blocks[b].insn_count ||
            f->insns[v + 1].op != vir::VIR_OP_I2P || f->insns[v + 1].a != v ||
            L->allocation->slot[v + 1] != VIR_BLOCK_NONE ||
            !x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE))
            return 0;
        ptr = v + 1;
        load = v + 2;
    } else if (i->op != vir::VIR_OP_PTRADD)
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
    return (L->function->insns[v].op == vir::VIR_OP_PTRADD &&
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

    if (i->op == vir::VIR_OP_LOAD)
        return !(i->flags & (vir::VIR_INSN_FLAG_MS | vir::VIR_INSN_FLAG_VOL)) &&
               (1u << VIR_INSN_FLAG_WIDTH_LOG2(i->flags)) <= width &&
               (i->type == vir::VIR_TYPE_I32 || i->type == vir::VIR_TYPE_I64);
    if (i->op == vir::VIR_OP_AND && (x64_vir_value_immediate(f, i->b, &mask) ||
                                     x64_vir_value_immediate(f, i->a, &mask)))
        return mask >= 0 && mask < (INT64_C(1) << (width * 8));
    return false;
}

/* An IR i32 does not itself guarantee zero upper bits: parameters, calls,
 * signed narrow loads and identity truncations can retain arbitrary bits. */
VPRIV bool x64_vir_value_upper_half_is_clear(const vir::Function *f, uint32_t v)
{
    const vir::Insn *i = &f->insns[v];
    if (i->type != vir::VIR_TYPE_I32)
        return false;
    switch (i->op) {
    case vir::VIR_OP_ICONST:
        return !(i->b >> 31);
    case vir::VIR_OP_TRUNC:
        return f->insns[i->a].op ==
               vir::VIR_OP_CRC32C64; /* CRC32Q clears the upper half. */
    case vir::VIR_OP_LOAD:
    case vir::VIR_OP_EXT:
        return !(i->flags & vir::VIR_INSN_FLAG_MS);
    case vir::VIR_OP_ADD:
    case vir::VIR_OP_SUB:
    case vir::VIR_OP_MUL:
    case vir::VIR_OP_AND:
    case vir::VIR_OP_OR:
    case vir::VIR_OP_XOR:
    case vir::VIR_OP_NEG:
    case vir::VIR_OP_NOT:
    case vir::VIR_OP_ICMP:
    case vir::VIR_OP_FCMP:
    case vir::VIR_OP_F2S:
    case vir::VIR_OP_F2U:
    case vir::VIR_OP_SDIV:
    case vir::VIR_OP_UDIV:
    case vir::VIR_OP_SREM:
    case vir::VIR_OP_UREM:
    case vir::VIR_OP_SMULHI:
    case vir::VIR_OP_UMULHI:
        return true;
    case vir::VIR_OP_BITCAST:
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
    if (source->type != vir::VIR_TYPE_I32)
        return false;
    if ((source->op == vir::VIR_OP_LOAD || source->op == vir::VIR_OP_EXT) &&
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
    uint64_t n =
        static_cast<uint64_t>(x64_vir_constant_bits(&L->function->insns[i->c]));
    bool copy = i->op == vir::VIR_OP_MEMCPY;
    if (!copy) {
        if (n >= 16)
            x64_record_emit_three_registers(e, X64_OP_FXOR, 16, XMM0 + 14,
                                            XMM0 + 14, XMM0 + 14);
        if (n & 15)
            x64_record_emit_move_immediate(e, L->general_temporary, 0);
    }
    codegen_lvalue to = x64_vir_memory_operand(L, i->a, dst), from = {0};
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
    } else
        x64_record_emit_three_registers(
            e, X64_OP_TEST, x64_vir_type_size(L->function->insns[value].type),
            X64_REGISTER_NONE, reg, reg);
    return cc;
}
