/* The walker's lowering interface for builtins and control: atomics, varargs, labels, jumps; what the builder does not handle. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

/* sequentially consistent; a result is zero-extended (an i32 for 4 bytes or less) */
VPRIV int virbuild_atomic(codegen_context *e, int op, int size, int rp, int rv,
                          int rexp)
{
    uint32_t ty = virbuild_integer_type(size),
             fl = virbuild_memory_flags_make(size, static_cast<uint32_t>(size),
                                             false),
             p, v = 0;
    int r;

    if (op == WALK_ATOMIC_FENCE) {
        virbuild_insn_append(e, vir::VIR_OP_AFENCE, vir::VIR_TYPE_VOID, 0, 0, 0,
                             0);
        virbuild_store_table_clear(e, true);
        return -1;
    }
    p = virbuild_register_read(e, rp, vir::VIR_TYPE_PTR);
    if (op != WALK_ATOMIC_LOAD)
        v = virbuild_register_read(e, rv, ty);
    virbuild_store_table_clear(e, true);
    switch (op) {
    case WALK_ATOMIC_LOAD:
        v = virbuild_insn_append(e, vir::VIR_OP_ALOAD, ty, fl, p, 0, 0);
        break;
    case WALK_ATOMIC_STORE:
        virbuild_insn_append(e, vir::VIR_OP_ASTORE, vir::VIR_TYPE_VOID, fl, p,
                             v, 0);
        return -1;
    case WALK_ATOMIC_EXCHANGE:
        v = virbuild_insn_append(e, vir::VIR_OP_AXCHG, ty, fl, p, v, 0);
        break;
    case WALK_ATOMIC_ADD:
        v = virbuild_insn_append(e, vir::VIR_OP_AXADD, ty, fl, p, v, 0);
        break;
    default:
        v = virbuild_insn_append(e, vir::VIR_OP_ACAS, ty, fl, p,
                                 virbuild_register_read(e, rexp, ty), v);
        break;
    }
    r = virbuild_treg(e);
    virbuild_register_write(e, r, v);
    if (size < 4) /* (the narrow value zero-extended, as the hardware's) */
        virbuild_ext(e, r, size, false);
    return r;
}

VPRIV int virbuild_tlsaddr(codegen_context *e, uint32_t ref, int model)
{
    if (!CODEGEN_IS_X64(e->compile_context) && model <= 2) {
        /* arm64: tlsaddr, lowered as the direct emitter's sequences (x0, x1); on Darwin
           model 3, the TLV thunk */
        int r = virbuild_treg(e);
        if (CODEGEN_IS_DARWIN(e->compile_context))
            model = 3;

        virbuild_register_write(
            e, r,
            virbuild_insn_append(e, vir::VIR_OP_TLSADDR, vir::VIR_TYPE_PTR, 0,
                                 ref, static_cast<uint32_t>(model), 0));
        return r;
    }
    /* Windows has one model (_tls_index and the TEB's array), as the direct
       emitter: an extern or exported variable is reached the same way. */
    if (CODEGEN_IS_WIN64(e->compile_context))
        model = 0;
    if (!CODEGEN_IS_X64(e->compile_context) || model > 2)
        virbuild_fail(e, VIRBUILD_FAILURE(thread_local));
    int r = virbuild_treg(e);
    uint32_t addr;
    if (model == 2) {
        /* General dynamic (x86-64 ELF): a call without arguments that returns
           the address in rax.  Its callee is the variable as a
           CODEGEN_REFERENCE_TLS_GD reference, which the lowering prints as
           the linker-relaxable `data16 leaq x@TLSGD(%rip), %rdi; call
           __tls_get_addr` (the direct emitter's sequence); otherwise it is an
           ordinary call: caller-saved registers clobbered, rsp aligned.
           Signature: no groups, one integer word as the result. */
        const uint32_t signature[3] = {
            0,
            static_cast<uint32_t>(vir::VIR_GROUP_REG) | (1u << 4) |
                (static_cast<uint32_t>(vir::VIR_CLASS_INT) << 8),
            8u | (3u << 28)};
        uint32_t sig = virbuild_extra_append(e, signature, 3);
        uint32_t none = 0;
        uint32_t operands = virbuild_extra_append(e, &none, 1);
        uint32_t fn = virbuild_constant_make(
            e, vir::VIR_OP_SYMADDR, vir::VIR_TYPE_PTR,
            CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_TLS_GD,
                                   CODEGEN_REFERENCE_INDEX(ref)),
            0, 0);
        uint32_t call = virbuild_insn_append(
            e, vir::VIR_OP_CALL, vir::VIR_TYPE_I64, 0, fn, sig, operands);
        virbuild_store_table_clear(e, true);
        addr = virbuild_value_convert(e, call, vir::VIR_TYPE_PTR);
    } else if (model == 1) {
        uint32_t base = virbuild_constant_make(
            e, vir::VIR_OP_SYMADDR, vir::VIR_TYPE_PTR,
            CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_TLS_BASE, 0), 0, 0);
        uint32_t offset = virbuild_constant_make(
            e, vir::VIR_OP_SYMADDR, vir::VIR_TYPE_PTR,
            CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_TLS_OFFSET,
                                   CODEGEN_REFERENCE_INDEX(ref)),
            0, 0);
        addr = virbuild_insn_append(
            e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, base,
            virbuild_value_convert(e, offset, vir::VIR_TYPE_I64), 0);
    } else {
        addr = virbuild_constant_make(
            e, vir::VIR_OP_SYMADDR, vir::VIR_TYPE_PTR,
            CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_TLS_LE,
                                   CODEGEN_REFERENCE_INDEX(ref)),
            0, 0);
    }
    virbuild_register_write(e, r, addr);
    return r;
}
/* __builtin_frame_address, __builtin_return_address: frameaddr, retaddr */
VPRIV codegen_value virbuild_frame(codegen_context *e, bool ret, uint32_t level)
{
    int r = virbuild_treg(e);
    uint32_t op;
    if (ret) {
        op = vir::VIR_OP_RETADDR;
    } else {
        op = vir::VIR_OP_FRAMEADDR;
    }

    virbuild_register_write(
        e, r, virbuild_insn_append(e, op, vir::VIR_TYPE_PTR, 0, level, 0, 0));
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}
/* alloca, VLAs and their scopes: the stack pointer as VIR's alloca, stacksave and stackrestore */
VPRIV codegen_value virbuild_alloca(codegen_context *e, codegen_value n)
{
    uint32_t size = virbuild_walker_value_get(e, &n, vir::VIR_TYPE_I64);
    int r;

    if (n.kind == CODEGEN_VALUE_REGISTER)
        virbuild_tfree(e, n.register_number);
    r = virbuild_treg(e);
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::VIR_OP_ALLOCA,
                                                 vir::VIR_TYPE_PTR, 0, size, 0,
                                                 0));
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}
VPRIV int virbuild_spget(codegen_context *e)
{
    int r = virbuild_treg(e);

    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::VIR_OP_STACKSAVE,
                                                 vir::VIR_TYPE_PTR, 0, 0, 0,
                                                 0));
    return r;
}
VPRIV void virbuild_spset(codegen_context *e, int r)
{
    virbuild_insn_append(e, vir::VIR_OP_STACKRESTORE, vir::VIR_TYPE_VOID, 0,
                         virbuild_register_read(e, r, vir::VIR_TYPE_PTR), 0, 0);
    virbuild_tfree(e, r);
}
/* __builtin_setjmp, __builtin_longjmp: setjmp and longjmp */
VPRIV codegen_value virbuild_setjmp(codegen_context *e, int rbuf)
{
    uint32_t p = virbuild_register_read(e, rbuf, vir::VIR_TYPE_PTR);
    int r;

    virbuild_tfree(e, rbuf);
    virbuild_store_table_clear(e, false);
    r = virbuild_treg(e);
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::VIR_OP_SETJMP,
                                                 vir::VIR_TYPE_I32, 0, p, 0,
                                                 0));
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}
VPRIV void virbuild_longjmp(codegen_context *e, int rbuf)
{
    uint32_t p = virbuild_register_read(e, rbuf, vir::VIR_TYPE_PTR);

    virbuild_tfree(e, rbuf);
    virbuild_block_terminate(e, vir::VIR_OP_LONGJMP, p, 0, 0, 0);
}
/* A nonvolatile register-only CRC32Q has one tied accumulator and one
 * input. Keep both as SSA values so the x86 allocator sees the tie. */
VPRIV bool virbuild_asm_is_crc32q(cc::Context *c, const ast_asm_statement *a)
{
    if (!CODEGEN_IS_X64(c) || !a->extended || a->go || a->vol || a->nout != 1 ||
        a->nin != 1 || a->nclob || a->nlabel ||
        strcmp(c->strs[a->tmpl - 1].s, "crc32q %1, %0") ||
        strcmp(c->strs[a->ops[0].constraint - 1].s, "+r") ||
        strcmp(c->strs[a->ops[1].constraint - 1].s, "r"))
        return false;

    for (unsigned k = 0; k < 2; k++) {
        const cc::node *operand = N(a->ops[k].expr);
        if (operand->op != cc::AST_NODE_VARIABLE ||
            !codegen_symbol_is_local_variable(c, operand->a) ||
            c->syms[operand->a].sc == cc::AST_STORAGE_REGISTER ||
            AST_QUALIFIED_TYPE_QUALIFIERS(operand->ty) ||
            !codegen_type_is_integer(c, operand->ty) ||
            codegen_type_is_bitint(c, operand->ty) ||
            virbuild_walk_type_size(c, operand->ty) != 8)
            return false;
    }
    return true;
}

namespace
{

/* the operand-free x86-64 instructions an asm statement may hold as VIR
   barriers (VIR_OP_BARRIER's flags: SPEC-vir.md's barrier kinds) */
struct AsmBarrierKind {
    const char *text;
    vir::BarrierKind kind;
};
constexpr AsmBarrierKind asm_barrier_kinds[] = {
    {"int3", vir::BarrierKind::Int3},
    {"ud2", vir::BarrierKind::Ud2},
    {"pause", vir::BarrierKind::Pause},
    {"nop", vir::BarrierKind::Nop},
};

/* t without leading and trailing blanks and one trailing ';' */
bool asm_template_equals(const char *t, const char *want)
{
    size_t n = strlen(want);

    while (*t == ' ' || *t == '\t' || *t == '\n')
        t++;
    if (strncmp(t, want, n))
        return false;
    t += n;
    while (*t == ' ' || *t == '\t' || *t == '\n' || *t == ';')
        t++;
    return !*t;
}

/* an asm without outputs, labels or clobbers but memory and cc: its
   template empty (inputs evaluated, PartitionAlloc's
   asm volatile("" : : "r"(p) : "memory")) or one of asm_barrier_kinds
   (PA_IMMEDIATE_CRASH's int3; ud2) */
bool virbuild_asm_barrier(codegen_context *e, const ast_asm_statement *a)
{
    cc::Context *c = e->compile_context;
    bool memory = false;
    vir::BarrierKind kind = vir::BarrierKind::Compiler;

    if (a->go || a->nout || a->nlabel || !a->tmpl)
        return false;
    for (uint32_t clobber : a->clobbers_range()) {
        const char *s = c->strs[clobber - 1].s;

        if (!strcmp(s, "memory"))
            memory = true;
        else if (strcmp(s, "cc"))
            return false;
    }
    const char *t = c->strs[a->tmpl - 1].s;
    if (!asm_template_equals(t, "")) {
        bool known = false;

        if (!CODEGEN_IS_X64(c) || a->nin)
            return false;
        for (const AsmBarrierKind &k : asm_barrier_kinds)
            if (asm_template_equals(t, k.text)) {
                kind = k.kind;
                known = true;
            }
        if (!known)
            return false;
    }
    for (uint32_t i = 0; i < a->nin; i++) {
        const char *constraint = c->strs[a->ops[i].constraint - 1].s;

        for (const char *q = constraint; *q; q++)
            if (*q == 'm' || *q == 'o' || *q == 'V' || *q == 'p' ||
                (*q >= '0' && *q <= '9'))
                return false; /* (memory or tied operands: not values) */
    }
    for (uint32_t i = 0; i < a->nin; i++) {
        codegen_value v = virbuild_walk_value_emit(e, a->ops[i].expr);

        if (v.kind == CODEGEN_VALUE_REGISTER)
            virbuild_tfree(e, v.register_number);
    }
    if (kind == vir::BarrierKind::Compiler && !memory)
        return true;
    virbuild_insn_append(e, vir::VIR_OP_BARRIER, vir::VIR_TYPE_VOID,
                         std::to_underlying(kind), 0, 0, 0);
    virbuild_store_table_clear(e, true);
    return true;
}

} // namespace

VPRIV void virbuild_asm(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const ast_asm_statement *a = &c->asms[N(n)->a];
    if (virbuild_asm_barrier(e, a))
        return;
    if (codegen::virbuild_asm_operands(e, N(n)->a))
        return;
    if (!virbuild_asm_is_crc32q(c, a))
        virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
    uint32_t out = a->ops[0].expr;
    codegen_lvalue dest = virbuild_walk_lvalue_emit(e, out);
    codegen_value acc = virbuild_walk_lvalue_reload(e, &dest, N(out)->ty);
    codegen_value word = virbuild_walk_value_emit(e, a->ops[1].expr);
    uint32_t seed = virbuild_walker_value_get(e, &acc, vir::VIR_TYPE_I64);
    uint32_t data = virbuild_walker_value_get(e, &word, vir::VIR_TYPE_I64);
    int r = virbuild_result_register_pick(e, &acc, &word);
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::VIR_OP_CRC32C64,
                                                 vir::VIR_TYPE_I64, 3, seed,
                                                 data, 0));
    virbuild_walk_lvalue_store_register(e, &dest, N(out)->ty, r);
    virbuild_tfree(e, r);
    if (dest.kind == CODEGEN_LVALUE_REGISTER)
        virbuild_tfree(e, dest.register_number);
}
namespace codegen
{
/* an i32 field of the va_list at rap */
static uint32_t virbuild_va_field_load(codegen_context *e, int rap,
                                       int64_t offset, int size)
{
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = static_cast<uint8_t>(rap),
                        .align = 4,
                        .offset = offset};
    int r = virbuild_treg(e);
    uint32_t v;
    uint32_t ty = vir::VIR_TYPE_I32;

    if (size == 8)
        ty = vir::VIR_TYPE_PTR;
    virbuild_load(e, r, &l, size, true);
    v = virbuild_register_read(e, r, ty);
    virbuild_tfree(e, r);
    return v;
}

static void virbuild_va_field_store(codegen_context *e, int rap, int64_t offset,
                                    int size, uint32_t v)
{
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = static_cast<uint8_t>(rap),
                        .align = 4,
                        .offset = offset};
    int r = virbuild_treg(e);

    virbuild_register_write(e, r, v);
    virbuild_store(e, r, &l, size);
    virbuild_tfree(e, r);
}

/* v rounded up to a multiple of 16 (an i32 offset or a pointer) */
static uint32_t virbuild_va_align16(codegen_context *e, uint32_t v, uint32_t ty)
{
    uint32_t it = ty, q = v;

    if (ty == vir::VIR_TYPE_PTR) {
        it = vir::VIR_TYPE_I64;
        q = virbuild_insn_append(e, vir::VIR_OP_P2I, it, 0, v, 0, 0);
    }
    q = virbuild_insn_append(e, vir::VIR_OP_ADD, it, 0, q,
                             virbuild_constant_integer(e, it, 15), 0);
    q = virbuild_insn_append(e, vir::VIR_OP_AND, it, 0, q,
                             virbuild_constant_integer(e, it, -16), 0);
    if (ty == vir::VIR_TYPE_PTR)
        q = virbuild_insn_append(e, vir::VIR_OP_I2P, ty, 0, q, 0, 0);
    return q;
}

/* to lbl when the i32 v compares with k as op says */
static void virbuild_va_branch(codegen_context *e, int op, uint32_t v,
                               uint32_t lbl, int64_t k = 0, bool sgn = true)
{
    int r = virbuild_treg(e);

    virbuild_register_write(e, r, v);
    virbuild_cmpbr(e, op, 4, sgn,
                   VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                               .register_number = static_cast<uint8_t>(r)),
                   codegen_value_constant(k), lbl);
}

/* the register save area's next slots, when the va_list's offset field (24: __gr_offs, 28:
   __vr_offs) has room for `bytes` more, else to lstack; r gets the address */
static void virbuild_va_registers(codegen_context *e, int rap, int r,
                                  int64_t field, int64_t top, int64_t bytes,
                                  bool al16, uint32_t lstack)
{
    uint32_t off = virbuild_va_field_load(e, rap, field, 4), next, base;

    virbuild_va_branch(e, lex::LEX_TOKEN_GREATER_EQUAL, off, lstack);
    if (al16)
        off = virbuild_va_align16(e, off, vir::VIR_TYPE_I32);
    next = virbuild_insn_append(
        e, vir::VIR_OP_ADD, vir::VIR_TYPE_I32, 0, off,
        virbuild_constant_integer(e, vir::VIR_TYPE_I32, bytes), 0);
    virbuild_va_field_store(e, rap, field, 4, next);
    virbuild_va_branch(e, lex::LEX_TOKEN_GREATER, next, lstack);
    base = virbuild_va_field_load(e, rap, top, 8);
    {
        int q = virbuild_treg(e);

        virbuild_register_write(e, q, off);
        virbuild_ext(e, q, 4, true);
        off = virbuild_register_read(e, q, vir::VIR_TYPE_I64);
        virbuild_tfree(e, q);
    }
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vir::VIR_OP_PTRADD,
                                                 vir::VIR_TYPE_PTR, 0, base,
                                                 off, 0));
}

/* AAPCS64's va_arg (not Apple's), as va_arg_ in arch/a64/codegen/builtin.cpp: from the
   general or the FP/SIMD register save area while its offset is negative, else from
   __stack; an HFA's members, 16 bytes apart in the save area, copied together first */
VPRIV int virbuild_va_arg_aapcs64(codegen_context *e, int rap,
                                  cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    bool big = codegen_type_is_record_like(c, t) && size > 16;
    bool al16 = size != 0 && !big && a64_abi_type_alignment(c, t) == 16;
    int64_t nreg = static_cast<int64_t>((size + 7) / 8);
    uint32_t lstack = virbuild_walk_label_new(e),
             ldone = virbuild_walk_label_new(e);
    int r = virbuild_treg(e), hn = 0, hb;

    if (codegen_type_is_bool_vector(c, t) &&
        (T(c, t)->n == 64 || T(c, t)->n == 128))
        virbuild_fail(e, VIRBUILD_FAILURE(variadic_argument));
    if (big)
        nreg = 1;
    if (codegen_type_is_float(c, t)) {
        virbuild_va_registers(e, rap, r, 28, 16, 16, false, lstack);
        nreg = 1;
        if (size > 8)
            nreg = 2;
        al16 = size > 8;
    } else if ((hb = a64_abi_hfa_classify(c, t, &hn))) {
        int64_t sl = virbuild_walk_slot_permanent(e, 64, 16);
        codegen_lvalue to = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = sl};
        int q = virbuild_treg(e);

        virbuild_va_registers(e, rap, r, 28, 16, 16 * hn, false, lstack);
        for (int k = 0; k < hn; k++)
            for (int w = 0; w < hb; w += 8) {
                int n = hb - w;
                if (n > 8)
                    n = 8;
                codegen_lvalue from = {.kind = CODEGEN_LVALUE_REGISTER,
                                       .register_number =
                                           static_cast<uint8_t>(r),
                                       .align = 4,
                                       .offset = 16 * k + w};

                virbuild_load(e, q, &from, n, false);
                to.offset = sl + hb * k + w;
                virbuild_store(e, q, &to, n);
            }
        virbuild_tfree(e, q);
        to.offset = sl;
        q = virbuild_laddr(e, &to);
        virbuild_register_write(
            e, r, virbuild_register_read(e, q, vir::VIR_TYPE_PTR));
        virbuild_tfree(e, q);
        nreg = static_cast<int64_t>((size + 7) / 8);
        big = false;
        al16 = a64_abi_type_alignment(c, t) >= 16;
    } else {
        virbuild_va_registers(e, rap, r, 24, 8, nreg * 8, al16, lstack);
    }
    virbuild_jump(e, ldone);
    virbuild_label(e, lstack);
    {
        uint32_t p = virbuild_va_field_load(e, rap, 0, 8);

        if (al16)
            p = virbuild_va_align16(e, p, vir::VIR_TYPE_PTR);
        virbuild_register_write(e, r, p);
        virbuild_va_field_store(
            e, rap, 0, 8,
            virbuild_insn_append(
                e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, p,
                virbuild_constant_integer(e, vir::VIR_TYPE_I64, nreg * 8), 0));
    }
    virbuild_label(e, ldone);
    if (big) {
        codegen_lvalue m = {.kind = CODEGEN_LVALUE_REGISTER,
                            .register_number = static_cast<uint8_t>(r),
                            .align = 8};

        virbuild_load(e, r, &m, 8, false);
    }
    return r;
}

/* System V's va_arg (3.5.7), as x64_va_arg in arch/x64/codegen/abi.cpp: the words from the
   register save area while gp_offset and fp_offset leave room for all of them, gathered
   into a temporary; else from overflow_arg_area */
VPRIV int virbuild_va_arg_sysv(codegen_context *e, int rap,
                               cc::ast_qualified_type t)
{
    walk_argument a;
    uint32_t lstack = virbuild_walk_label_new(e),
             ldone = virbuild_walk_label_new(e);
    int r = virbuild_treg(e), ng = 0, nf = 0;

    virbuild_classify(e, t, &a, true);
    for (int w = 0; w < a.eightbyte_count; w++) {
        if (a.classes[w] == WALK_ARGUMENT_SSE)
            nf++;
        else
            ng++;
    }
    if (!a.is_in_memory && a.eightbyte_count) {
        uint32_t gp = virbuild_va_field_load(e, rap, 0, 4),
                 fp = virbuild_va_field_load(e, rap, 4, 4), area;
        int64_t tmp = virbuild_walk_slot_temporary(e, 16, 16);
        int q = virbuild_treg(e);

        if (ng)
            virbuild_va_branch(e, lex::LEX_TOKEN_GREATER, gp, lstack,
                               48 - 8 * ng, false);
        if (nf)
            virbuild_va_branch(e, lex::LEX_TOKEN_GREATER, fp, lstack,
                               176 - 16 * nf, false);
        area = virbuild_va_field_load(e, rap, 16, 8);
        for (int w = 0; w < a.eightbyte_count; w++) {
            uint32_t *cursor = &gp;
            int64_t step = 8;
            int pr = virbuild_treg(e), x = virbuild_treg(e);

            if (a.classes[w] == WALK_ARGUMENT_SSE) {
                cursor = &fp;
                step = 16;
            }
            virbuild_register_write(e, x, *cursor);
            virbuild_ext(e, x, 4, false);
            virbuild_register_write(
                e, pr,
                virbuild_insn_append(
                    e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, area,
                    virbuild_register_read(e, x, vir::VIR_TYPE_I64), 0));
            virbuild_tfree(e, x);
            codegen_lvalue from = {.kind = CODEGEN_LVALUE_REGISTER,
                                   .register_number = static_cast<uint8_t>(pr),
                                   .align = 8},
                           to = {.kind = CODEGEN_LVALUE_FRAME,
                                 .align = 8,
                                 .offset = tmp + 8 * w};

            virbuild_load(e, q, &from, 8, false);
            virbuild_store(e, q, &to, 8);
            if (a.is_vector) {
                /* (a 16-byte vector: its whole xmm slot, SSE and SSEUP) */
                from.offset = 8;
                to.offset += 8;
                virbuild_load(e, q, &from, 8, false);
                virbuild_store(e, q, &to, 8);
            }
            virbuild_tfree(e, pr);
            *cursor = virbuild_insn_append(
                e, vir::VIR_OP_ADD, vir::VIR_TYPE_I32, 0, *cursor,
                virbuild_constant_integer(e, vir::VIR_TYPE_I32, step), 0);
        }
        virbuild_tfree(e, q);
        virbuild_va_field_store(e, rap, 0, 4, gp);
        virbuild_va_field_store(e, rap, 4, 4, fp);
        {
            codegen_lvalue at = {
                .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = tmp};
            int ta = virbuild_laddr(e, &at);

            virbuild_register_write(
                e, r, virbuild_register_read(e, ta, vir::VIR_TYPE_PTR));
            virbuild_tfree(e, ta);
        }
        virbuild_jump(e, ldone);
    }
    virbuild_label(e, lstack);
    {
        uint32_t p = virbuild_va_field_load(e, rap, 8, 8);

        /* (an empty aggregate takes no room, nor alignment padding) */
        if (a.size && a.align > 8) {
            uint32_t i = virbuild_insn_append(e, vir::VIR_OP_P2I,
                                              vir::VIR_TYPE_I64, 0, p, 0, 0);
            i = virbuild_insn_append(
                e, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0, i,
                virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                          static_cast<int64_t>(a.align) - 1),
                0);
            i = virbuild_insn_append(
                e, vir::VIR_OP_AND, vir::VIR_TYPE_I64, 0, i,
                virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                          -static_cast<int64_t>(a.align)),
                0);
            p = virbuild_insn_append(e, vir::VIR_OP_I2P, vir::VIR_TYPE_PTR, 0,
                                     i, 0, 0);
        }
        virbuild_register_write(e, r, p);
        virbuild_va_field_store(
            e, rap, 8, 8,
            virbuild_insn_append(
                e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, p,
                virbuild_constant_integer(
                    e, vir::VIR_TYPE_I64,
                    static_cast<int64_t>((a.size + 7) &
                                         ~static_cast<uint64_t>(7))),
                0));
    }
    virbuild_label(e, ldone);
    return r;
}
} // namespace codegen

/* the va_list at rap points at the first unnamed argument (Apple's: on the stack; Windows x64's:
   its word in the caller's argument area, where the prologue stored the register words) */
VPRIV void virbuild_va_start(codegen_context *e, int rap)
{
    /* (the lowering starts the function's own kind of va_list) */
    const virbuild_context *V = e->vir_builder;
    if (CODEGEN_IS_X64(e->compile_context) &&
        e->msabi != vir::signature_is_ms(V->extra[V->function_signature]))
        virbuild_fail(e, VIRBUILD_FAILURE(variadic_start));
    virbuild_insn_append(e, vir::VIR_OP_VA_START, vir::VIR_TYPE_VOID, 0,
                         virbuild_register_read(e, rap, vir::VIR_TYPE_PTR), 0,
                         0);
    virbuild_store_table_clear(e, true);
}
/* the address of the next argument of va_list *rap, which moves past it (as va_arg_ in
 * arch/a64/codegen/builtin.cpp); Apple's va_list is a pointer into the stack arguments,
 * 8 bytes each (16-aligned ones aligned first, records over 16 bytes by reference) */
/* (not inlined: its walk_argument, 3 KB, would be in the frame of every
   level of the walker's expression recursion) */
__attribute__((noinline)) VPRIV int virbuild_va_arg(codegen_context *e, int rap,
                                                    cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    bool big = codegen_type_is_record_like(c, t) && size > 16;
    codegen_lvalue ap = {.kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = static_cast<uint8_t>(rap),
                         .align = 8};
    uint32_t p, q;
    int r, rn;

    if (CODEGEN_IS_X64(c) && e->msabi) {
        /* Windows x64 (or ms_abi): each argument one word, its value or (not 1, 2, 4 or 8 bytes, or a
           vector or __int128) the address of a copy */
        walk_argument a;
        x64w_classify(e, t, &a, true);
        r = virbuild_treg(e);
        virbuild_load(e, r, &ap, 8, false);
        p = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);
        q = virbuild_insn_append(
            e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, p,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, 8), 0);
        rn = virbuild_treg(e);
        virbuild_register_write(e, rn, q);
        virbuild_store(e, rn, &ap, 8);
        virbuild_tfree(e, rn);
        if (a.is_in_memory || a.is_sse_up) {
            codegen_lvalue m = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = static_cast<uint8_t>(r),
                                .align = 8};
            virbuild_load(e, r, &m, 8, false);
        }
        return r;
    }
    if (CODEGEN_IS_X64(c))
        return codegen::virbuild_va_arg_sysv(e, rap, t);
    if (!CODEGEN_IS_DARWIN(c))
        return codegen::virbuild_va_arg_aapcs64(e, rap, t);
    r = virbuild_treg(e);
    virbuild_load(e, r, &ap, 8, false);
    p = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);
    if (size && !big && a64_abi_type_alignment(c, t) == 16) {
        q = virbuild_insn_append(e, vir::VIR_OP_P2I, vir::VIR_TYPE_I64, 0, p, 0,
                                 0);
        q = virbuild_insn_append(
            e, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0, q,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, 15), 0);
        q = virbuild_insn_append(
            e, vir::VIR_OP_AND, vir::VIR_TYPE_I64, 0, q,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, -16), 0);
        p = virbuild_insn_append(e, vir::VIR_OP_I2P, vir::VIR_TYPE_PTR, 0, q, 0,
                                 0);
    }
    int64_t selected;
    if (big) {
        selected = 8;
    } else {
        selected = static_cast<int64_t>((size + 7) & ~static_cast<uint64_t>(7));
    }
    q = virbuild_insn_append(
        e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, p,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, selected), 0);
    rn = virbuild_treg(e);
    virbuild_register_write(e, rn, q);
    virbuild_store(e, rn, &ap, 8);
    virbuild_tfree(e, rn);
    virbuild_register_write(e, r, p);
    if (big) {
        codegen_lvalue m = {.kind = CODEGEN_LVALUE_REGISTER,
                            .register_number = static_cast<uint8_t>(r),
                            .align = 8};

        virbuild_load(e, r, &m, 8, false);
    }
    return r;
}
VPRIV void virbuild_retrec(codegen_context *e, int raddr,
                           const walk_argument *r, uint32_t lbl)
{
    codegen_lvalue at = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = r->slot};
    int q;
    uint32_t lanes, es, stride;
    int bool_kind = codegen::virbuild_bool_vector_result(
        e, e->walk_state->return_type, &lanes);
    if (bool_kind == 1) {
        uint32_t v = codegen::virbuild_bool_vector_result_pack(e, raddr, lanes);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = vir::VIR_TYPE_F64;
        q = -1;
    } else if (bool_kind == 4) {
        uint32_t v = codegen::virbuild_bool_vector_result_pack16(e, raddr);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = vir::VIR_TYPE_I64X2;
        q = -1;
    } else if (bool_kind == 2) {
        for (uint32_t i = 0; i < lanes; i++)
            virbuild_variable_write(
                e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE) + i,
                e->vir_builder->current_block,
                codegen::virbuild_bool_lane_load(e, raddr, i));
        q = -1;
    } else if (codegen::virbuild_small_vector_result(
                   e, e->walk_state->return_type, &lanes, &es, &stride)) {
        uint32_t v = codegen::virbuild_small_vector_result_pack(
            e, raddr, e->walk_state->return_type);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = virbuild_value_type(e, v);
        q = -1;
    } else if (!r->is_in_memory && r->is_vector && !r->is_record) {
        uint32_t ty = vir::VIR_TYPE_I64X2;
        if (r->size == 32)
            ty = vir::VIR_TYPE_I64X4;
        else if (r->size == 64)
            ty = vir::VIR_TYPE_I64X8;
        uint32_t v = virbuild_vector_load(e, ty, 8, raddr, 0);
        virbuild_variable_write(e,
                                static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE),
                                e->vir_builder->current_block, v);
        e->vir_builder->result_type = ty;
        q = -1;
    } else if (r->is_in_memory) {
        q = virbuild_treg(e);
        virbuild_load(e, q, &at, 8, false);
        virbuild_copy(e, q, raddr, r->size);
    } else {
        for (int j = 0; j < r->eightbyte_count; j++) {
            uint32_t ty;
            if (r->piece_bytes >= 16) {
                /* a q register's (binary128, a vector), or a ymm or zmm
                   register's (a split x86-64 vector) */
                uint32_t piece_type = vir::VIR_TYPE_I64X2;
                if (r->piece_bytes == 32)
                    piece_type = vir::VIR_TYPE_I64X4;
                else if (r->piece_bytes == 64)
                    piece_type = vir::VIR_TYPE_I64X8;
                uint32_t v = virbuild_vector_load(
                    e, piece_type, 8, raddr,
                    static_cast<int>(codegen::virbuild_piece_offset(r, j)));
                virbuild_variable_write(
                    e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE + j),
                    e->vir_builder->current_block, v);
                continue;
            }
            if (r->piece_bytes == 2) {
                at =
                    VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = (uint8_t)(raddr),
                                .offset = codegen::virbuild_piece_offset(r, j));
                virbuild_variable_write(
                    e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE + j),
                    e->vir_builder->current_block,
                    codegen::virbuild_half_piece_load(e, &at));
                continue;
            }
            if (r->classes[j] == WALK_ARGUMENT_INTEGER) {
                ty = vir::VIR_TYPE_I64;
            } else if (r->size == 4 || r->piece_bytes == 4) {
                ty = vir::VIR_TYPE_F32;
            } else {
                ty = vir::VIR_TYPE_F64;
            }
            if (ty == vir::VIR_TYPE_I64) {
                q = virbuild_treg(e);
            } else {
                q = virbuild_ftreg(e);
            }
            at = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                             .register_number = (uint8_t)(raddr),
                             .offset = codegen::virbuild_piece_offset(r, j));
            int bytes = 8;
            uint64_t left = r->size - 8 * static_cast<uint64_t>(j);

            /* a piece of 1, 2 or 4 bytes: its own, as for an argument.  A word
             * would read past what was stored and stall */
            if (ty == vir::VIR_TYPE_F32)
                bytes = 4;
            else if (ty == vir::VIR_TYPE_I64 &&
                     (left == 1 || left == 2 || left == 4))
                bytes = static_cast<int>(left);
            virbuild_load(e, q, &at, bytes, false);
            uint32_t v = virbuild_register_read(e, q, ty);
            virbuild_variable_write(
                e, static_cast<uint32_t>(VIRBUILD_RESULT_VARIABLE + j),
                e->vir_builder->current_block, v);
            virbuild_tfree(e, q);
        }
        q = -1;
    }
    virbuild_tfree(e, q);
    virbuild_tfree(e, raddr);
    virbuild_branch_emit(e, virbuild_label_block(e, lbl));
}
VPRIV bool virbuild_tail_return(codegen_context *e, uint32_t expr)
{
    (void)e, (void)expr;
    return false;
}

VPRIV void virbuild_trap(codegen_context *e)
{
    virbuild_block_terminate(e, vir::VIR_OP_TRAP, 0, 0, 0, 0);
}

namespace codegen
{
/* FLT_ROUNDS from FPCR.RMode, as clang: (fpcr + (1 << 22)) >> 22 & 3 (arm64) */
VPRIV codegen_value virbuild_flt_rounds(codegen_context *e)
{
    if (CODEGEN_IS_X64(e->compile_context))
        virbuild_fail(e, VIRBUILD_FAILURE(emitter_error));
    uint32_t x = virbuild_insn_append(e, vir::VIR_OP_FPCONTROL,
                                      vir::VIR_TYPE_I64, 0, 0, 0, 0);
    x = virbuild_insn_append(
        e, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0, x,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, 1 << 22), 0);
    x = virbuild_insn_append(
        e, vir::VIR_OP_LSHR, vir::VIR_TYPE_I64, 0, x,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, 22), 0);
    x = virbuild_value_convert(e, x, vir::VIR_TYPE_I32);
    x = virbuild_insn_append(e, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0, x,
                             virbuild_constant_integer(e, vir::VIR_TYPE_I32, 3),
                             0);
    int r = virbuild_treg(e);
    virbuild_register_write(e, r, x);
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}

VPRIV void virbuild_hint(codegen_context *e, uint32_t word)
{
    virbuild_insn_append(e, vir::VIR_OP_HINT, vir::VIR_TYPE_VOID, 0, word, 0,
                         0);
    virbuild_store_table_clear(e, true);
}

VPRIV void virbuild_debugtrap(codegen_context *e, uint32_t immediate)
{
    virbuild_insn_append(e, vir::VIR_OP_DEBUGTRAP, vir::VIR_TYPE_VOID, 0,
                         immediate, 0, 0);
    virbuild_store_table_clear(e, true);
}
} // namespace codegen

VPRIV void virbuild_prefetch(codegen_context *e, int r, int kind)
{
    uint32_t address = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);

    virbuild_insn_append(e, vir::VIR_OP_PREFETCH, vir::VIR_TYPE_VOID, 0,
                         address, static_cast<uint32_t>(kind), 0);
}

VPRIV void virbuild_barrier(codegen_context *e)
{
    virbuild_insn_append(e, vir::VIR_OP_BARRIER, vir::VIR_TYPE_VOID, 0, 0, 0,
                         0);
    virbuild_store_table_clear(e, true);
}

VPRIV void virbuild_dbgrow(codegen_context *e, uint32_t loc)
{
    e->current_location = loc;
}

VPRIV void virbuild_label(codegen_context *e, uint32_t l)
{
    virbuild_context *V = e->vir_builder;
    uint32_t b = virbuild_label_block(e, l);

    e->is_reachable = true;
    V->blocks[V->current_block].terminator = virbuild_preir_insn_add(
        e, vir::VIR_OP_BR, vir::VIR_TYPE_VOID, 0, b, 0, 0, V->current_block);
    V->current_block = b;
    V->store_count = 0;
    virbuild_walk_array_elements_clear(e, UINT32_MAX);
}

VPRIV void virbuild_jump(codegen_context *e, uint32_t l)
{
    virbuild_branch_emit(e, virbuild_label_block(e, l));
}
VPRIV void virbuild_jumpr(codegen_context *e, int r)
{
    virbuild_context *V = e->vir_builder;
    if (e->walk_state->instance)
        virbuild_fail(e, VIRBUILD_FAILURE(computed_goto));
    if (V->indirect_dispatch == VIRBUILD_BLOCK_NONE)
        V->indirect_dispatch = virbuild_block_new(e);
    uint32_t target = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);
    virbuild_tfree(e, r);
    virbuild_variable_write(e, VIRBUILD_JUMP_VARIABLE, V->current_block,
                            target);
    virbuild_branch_emit(e, V->indirect_dispatch);
}

VPRIV void virbuild_named(codegen_context *e, uint32_t ref)
{
    if (e->walk_state->instance)
        virbuild_fail(e, VIRBUILD_FAILURE(label_address));
    virbuild_context *V = e->vir_builder;
    VIRBUILD_ARRAY_GROW(V->indirect_targets, V->indirect_count,
                        V->indirect_capacity, 1);
    V->indirect_targets[V->indirect_count].reference = ref;
    V->indirect_targets[V->indirect_count++].block = V->current_block;
}
