/* vcc code generator: temporaries, frame slots, values, lvalues */
#include "port/jump.h"
#include "../../../codegen/codegen-internal.h"
namespace codegen
{

/* ---------------- temporaries and frame slots ---------------- */

VPRIV int treg(CodegenContext *e)
{
    for (int i = 0; i < CODEGEN_TEMPORARY_COUNT; i++)
        if (!((e->temporaries_in_use | e->temporaries_reserved) & (1u << i))) {
            e->temporaries_in_use |= 1u << i;
            if (codegen_temporary_registers[i] >= 19)
                e->callee_saved_used |= 1u << codegen_temporary_registers[i];
            return codegen_temporary_registers[i];
        }
    if (e->local_register_candidate_count ||
        (e->inline_free_temporaries &&
         e->inline_free_temporaries < CODEGEN_INLINE_FREE_SAFE) ||
        !e->spill)
        VLONGJMP(e->bail_jump,
                 2); /* emit_function tries again more carefully */
    {
        const CodegenFunctionInstance *f = e->function_instance;

        while (f->outer)
            f = f->outer;
        if (getenv("VCC_LEAKCHK"))
            codegen_diagnostic_report(e, e->current_location, "here");
        codegen_fatal_report(
            e, e->compile_context->syms[f->function].loc,
            "expression too complex (out of registers) in '%.*s'",
            static_cast<int>(
                common::intern_ents[e->compile_context->syms[f->function].name]
                    .len),
            common::intern_ents[e->compile_context->syms[f->function].name].s);
    }
}

VPRIV void tfree(CodegenContext *e, int r)
{
    int i = codegen_temporary_index(r);

    if (i >= 0)
        e->temporaries_in_use &= ~(1u << i);
}

VPRIV void val_free(CodegenContext *e, const CodegenValue *v)
{
    if (v->kind == CodegenValueRegister)
        tfree(e, v->register_number);
    else if (v->kind == CodegenValueRegisterPair)
        tfree(e, v->register_number), tfree(e, v->register_high);
}

VPRIV bool codegen_symbol_needs_got(cc::Context *c, uint32_t ref);

/* value into a (new) register; constants are materialised */
VPRIV int toreg(CodegenContext *e, CodegenValue *v)
{
    int r;

    switch (v->kind) {
    case CodegenValueRegister:
        return v->register_number;
    case CodegenValueRegisterPair:
        tfree(e, v->register_high);
        *v = codegen_value_register(v->register_number);
        return v->register_number;
    case CodegenValueConstant:
        r = treg(e);
        a64_record_emit_move_immediate(e, 1, r,
                                       static_cast<int64_t>(v->integer));
        *v = codegen_value_register(r);
        return r;
    case CodegenValueAddress:
        r = treg(e);
        a64_reference_address_emit(e, r, v->reference,
                                   static_cast<int64_t>(v->integer));
        *v = codegen_value_register(r);
        return r;
    default:
        r = treg(e);
        a64_record_emit_move_immediate(e, 1, r, 0);
        *v = codegen_value_register(r);
        return r;
    }
}

/* 128-bit value into a register pair */
VPRIV void toreg2(CodegenContext *e, CodegenValue *v, bool sgn)
{
    if (v->kind == CodegenValueRegisterPair)
        return;
    if (v->kind == CodegenValueConstant) {
        int lo = treg(e), hi = treg(e);

        a64_record_emit_move_immediate(
            e, 1, lo,
            static_cast<int64_t>(
                static_cast<uint64_t>(static_cast<U128>(v->integer))));
        a64_record_emit_move_immediate(
            e, 1, hi,
            static_cast<int64_t>(
                static_cast<uint64_t>(static_cast<U128>(v->integer) >> 64)));
        v->kind = CodegenValueRegisterPair,
        v->register_number = static_cast<uint8_t>(lo),
        v->register_high = static_cast<uint8_t>(hi);
        return;
    }
    {
        int lo = toreg(e, v), hi = treg(e);

        if (sgn)
            a64_record_emit_bitfield(e, A64OpSbfm, 1, hi, lo, 63, 63);
        else
            a64_record_emit_move_immediate(e, 1, hi, 0);
        v->kind = CodegenValueRegisterPair,
        v->register_number = static_cast<uint8_t>(lo),
        v->register_high = static_cast<uint8_t>(hi);
    }
}

/* address of an lvalue into a new register (or a constant address) */
VPRIV CodegenValue laddr(CodegenContext *e, CodegenLvalue *l)
{
    int r;

    switch (l->kind) {
    case CodegenLvalueSymbol:
        if (codegen_reference_is_weak(e->compile_context, l->reference))
            [[unlikely]] {
            r = treg(e);
            a64_reference_address_emit(e, r, l->reference, l->offset);
            return codegen_value_register(r);
        }
        return codegen_value_address(l->reference, l->offset);
    case CodegenLvalueFrame:
        r = treg(e);
        a64_record_emit_immediate(e, A64OpAddi, 1, r, A64RegisterFrame,
                                  l->offset);
        return codegen_value_register(r);
    case CodegenLvalueRegister:
        if (l->offset)
            a64_record_emit_immediate(e, A64OpAddi, 1, l->register_number,
                                      l->register_number, l->offset);
        l->offset = 0;
        return codegen_value_register(l->register_number);
    case CodegenLvalueLocalRegister:
        codegen_fatal_report(e, e->current_location,
                             "internal: address of a register variable");
    default:
        r = treg(e);
        a64_record_emit_move(e, 1, r, l->register_number);
        return codegen_value_register(r);
    }
}

VPRIV void copy_mem(CodegenContext *e, int dst, int src, uint64_t n)
{
    if (n <= 128) {
        uint64_t o = 0;
        int t = RX16; /* not x17: the backend uses it for large offsets */

        while (o < n) {
            uint64_t k;
            if (n - o >= 8) {
                k = 8;
            } else if (n - o >= 4) {
                k = 4;
            } else if (n - o >= 2) {
                k = 2;
            } else {
                k = 1;
            }

            a64_record_emit_memory(e, A64OpLd, a64_size_log2(k), 0, t, src,
                                   static_cast<int64_t>(o));
            a64_record_emit_memory(e, A64OpSt, a64_size_log2(k), 0, t, dst,
                                   static_cast<int64_t>(o));
            o += k;
        }
        return;
    }
    a64_call_memory_function_emit(e, CodegenLibraryMemcpy, dst, src, -1,
                                  static_cast<int64_t>(n));
}
} // namespace codegen
