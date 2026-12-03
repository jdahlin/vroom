/* The walker's lowering interface for inline assembly with operands (arm64):
   an asm instruction whose operands the builder fixes to registers
   (SPEC-vir.md 8.6, 15.10; the descriptors in preir.h) */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

namespace codegen
{
namespace
{

/* an operand as the builder plans it */
struct AsmPlan {
    uint32_t kind;   /* A64_ASM_OPERAND_* */
    uint8_t reg;     /* the VIR register byte, VIR_REGISTER_NONE none */
    uint32_t value;  /* inputs: the pre-IR value */
    uint32_t type;   /* register outputs: the VIR type */
    bool inout;      /* an output also read ("+") */
    bool early;      /* an early-clobber output ("&") */
    bool has_lvalue; /* register outputs: lvalue holds where it goes */
    codegen_lvalue lvalue;
    cc::ast_qualified_type ast_type;
    int64_t slot;          /* asm goto: the slot the register goes through */
    uint32_t slot_address; /* ... its address, in register slot_reg */
    uint8_t slot_reg;
};

/* the general register a clobber names (x0-x28, w0-w28), -1 none; *bad when
   it names one the function cannot give up (x18, fp, lr, sp, d8-d15) */
int asm_clobber_integer(const char *s, bool *bad)
{
    if ((s[0] == 'x' || s[0] == 'w') && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if (r == 18 || r > 28)
            *bad = true;
        return r;
    }
    if (!strcmp(s, "lr") || !strcmp(s, "fp") || !strcmp(s, "sp"))
        *bad = true;
    return -1;
}

/* the vector register a clobber names (v0-v31 and its other names), -1 none */
int asm_clobber_float(const char *s, bool *bad)
{
    if (s[0] && strchr("vqdshb", s[0]) && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if ((r >= 8 && r <= 15) || r > 31)
            *bad = true;
        return r;
    }
    return -1;
}

/* the VIR type of an integer or pointer operand of type t, VIR_TYPE_VOID if
   the builder does not take it in a general register */
uint32_t asm_integer_type(codegen_context *e, cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);

    if (codegen_type_is_pointer(c, t))
        return vir::VIR_TYPE_PTR;
    if (!codegen_type_is_integer(c, t) || codegen_type_is_bitint(c, t) ||
        size == 0 || size > 8)
        return vir::VIR_TYPE_VOID;
    if (size == 8)
        return vir::VIR_TYPE_I64;
    return vir::VIR_TYPE_I32;
}

/* the register a local register variable (register int x asm("x0")) is
   bound to, -1 none */
int asm_register_variable(codegen_context *e, uint32_t en)
{
    cc::Context *c = e->compile_context;

    if (N(en)->op != cc::AST_NODE_VARIABLE ||
        !codegen_symbol_is_local_variable(c, N(en)->a))
        return -1;
    int r = regvar_reg(c, N(en)->a);
    if (r > 30)
        virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
    return r;
}

/* the next free general register for an operand, from x0-x15 */
uint8_t asm_register_take(codegen_context *e, uint32_t *used)
{
    for (int r = 0; r < 16; r++)
        if (!(*used >> r & 1)) {
            *used |= 1u << r;
            return static_cast<uint8_t>(r);
        }
    virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
}

/* an input value that fits an immediate constraint cs: v as a constant */
bool asm_immediate_fits(const char *cs, const codegen_value *v)
{
    for (const char *p = cs; *p; p++) {
        if (!strchr("iInJKLMNsg", *p))
            continue;
        if (v->kind == CODEGEN_VALUE_ADDRESS) {
            if (*p == 'i' || *p == 's' || *p == 'g')
                return true;
        } else if (*p == 'g' ||
                   codegen_constraint_immediate_fits(*p, v->integer)) {
            return true;
        }
    }
    return false;
}

/*
 * asm goto: the block ends in an asmgoto whose targets are a block per label
 * that only jumps to it (8.6: a target has the asmgoto's block as its only
 * predecessor), then the fallthrough block; values has room for the
 * successors after the input values (preir.h)
 */
/* the register outputs of an asm goto, from their slots into their lvalues
   (in the block being built) */
void asm_goto_outputs_store(codegen_context *e, const ast_asm_statement *a,
                            const AsmPlan *plan)
{
    for (uint32_t i = 0; i < a->nout; i++) {
        const AsmPlan *o = &plan[i];

        if (o->kind != A64_ASM_OPERAND_REGISTER)
            continue;
        codegen_lvalue at = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = o->slot};
        codegen_value v = virbuild_walk_lvalue_reload(e, &at, o->ast_type);
        int r = virbuild_walk_value_to_register(e, &v);
        virbuild_walk_lvalue_store_register(e, &o->lvalue, o->ast_type, r);
        virbuild_tfree(e, r);
    }
}

void asm_goto_terminate(codegen_context *e, uint32_t index,
                        const uint32_t *words, uint32_t nw, uint32_t *values,
                        uint32_t nv, const AsmPlan *plan)
{
    virbuild_context *V = e->vir_builder;
    const ast_asm_statement *a = &e->compile_context->asms[index];
    uint32_t from = V->current_block, fall = virbuild_block_new(e);

    values[nv++] = 1 + a->nlabel;
    values[nv++] = fall;
    for (uint32_t k = 0; k < a->nlabel; k++)
        values[nv++] = virbuild_block_new(e);
    uint32_t b = virbuild_extra_append(e, words, nw);
    uint32_t vs = virbuild_extra_append(e, values, nv);
    V->blocks[from].terminator = virbuild_preir_insn_add(
        e, vir::VIR_OP_ASMGOTO, vir::VIR_TYPE_VOID, 0, index, b, vs, from);
    virbuild_store_table_clear(e, true);
    for (uint32_t k = 0; k < a->nlabel; k++) {
        V->current_block = V->extra[vs + nv - a->nlabel + k];
        V->store_count = 0;
        asm_goto_outputs_store(e, a, plan);
        virbuild_branch_emit(
            e, virbuild_label_block(
                   e, virbuild_walk_user_label_find(e, a->labels[k])));
    }
    V->current_block = fall;
    V->store_count = 0;
    asm_goto_outputs_store(e, a, plan);
}

} // namespace

/* asm statement a with operands as a VIR asm (arm64), true; false when it is
   not one this handles (the function then falls back) */
VPRIV bool virbuild_asm_operands(codegen_context *e, uint32_t index)
{
    cc::Context *c = e->compile_context;
    const ast_asm_statement *a = &c->asms[index];
    uint32_t nops = a->nout + a->nin, used = 0, fixed_used = 0;
    uint32_t clobbered_integer = 0, clobbered_float = 0;
    bool bad = false;

    if (CODEGEN_IS_X64(c) || WASM(c) || a->nlabel > 16 || nops > 24 || !a->tmpl)
        return false;
    for (uint32_t clobber : a->clobbers_range()) {
        const char *s = c->strs[clobber - 1].s;
        int r = asm_clobber_integer(s, &bad);

        if (r >= 0) {
            clobbered_integer |= 1u << r;
            continue;
        }
        r = asm_clobber_float(s, &bad);
        if (r >= 0) {
            clobbered_float |= 1u << r;
            continue;
        }
        if (strcmp(s, "memory") && strcmp(s, "cc"))
            bad = true;
    }
    if (bad)
        return false;
    used = clobbered_integer;
    AsmPlan *plan =
        static_cast<AsmPlan *>(__builtin_alloca((nops + 1) * sizeof(AsmPlan)));
    memset(plan, 0, (nops + 1) * sizeof(AsmPlan));
    /* the register variables' registers first, so no other operand takes one */
    for (uint32_t i = 0; i < nops; i++) {
        int r = asm_register_variable(e, a->ops[i].expr);

        if (r >= 0) {
            if (clobbered_integer >> r & 1)
                return false;
            fixed_used |= 1u << r;
        }
    }
    used |= fixed_used;
    /* outputs: where each goes */
    for (uint32_t i = 0; i < a->nout; i++) {
        const char *cs = c->strs[a->ops[i].constraint - 1].s;
        uint32_t en = a->ops[i].expr;
        AsmPlan *o = &plan[i];
        bool mem_ok = strpbrk(cs, "mQog") != nullptr,
             reg_ok = strpbrk(cs, "rg") != nullptr;

        o->ast_type = N(en)->ty;
        o->inout = strchr(cs, '+') != nullptr;
        o->early = strchr(cs, '&') != nullptr;
        if (mem_ok && !reg_ok) {
            codegen_lvalue l = virbuild_walk_lvalue_emit(e, en);
            int r = virbuild_laddr(e, &l);

            o->kind = A64_ASM_OPERAND_MEMORY;
            o->value = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);
            virbuild_tfree(e, r);
            continue;
        }
        if (!reg_ok)
            virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
        o->type = asm_integer_type(e, o->ast_type);
        if (o->type == vir::VIR_TYPE_VOID)
            virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
        o->kind = A64_ASM_OPERAND_REGISTER;
        o->lvalue = virbuild_walk_lvalue_emit(e, en);
        o->has_lvalue = true;
        int r = asm_register_variable(e, en);
        if (r >= 0)
            o->reg = static_cast<uint8_t>(r);
        else
            o->reg = vir::VIR_REGISTER_NONE;
        if (o->inout) {
            codegen_lvalue l2 = o->lvalue;
            codegen_value v = virbuild_walk_lvalue_reload(e, &l2, o->ast_type);

            o->value = virbuild_walker_value_get(e, &v, o->type);
            if (v.kind == CODEGEN_VALUE_REGISTER)
                virbuild_tfree(e, v.register_number);
        }
    }
    /* inputs */
    for (uint32_t i = a->nout; i < nops; i++) {
        const char *cs = c->strs[a->ops[i].constraint - 1].s;
        uint32_t en = a->ops[i].expr;
        AsmPlan *o = &plan[i];
        bool reg_ok = strpbrk(cs, "rpg") != nullptr,
             mem_ok = strpbrk(cs, "mQog") != nullptr;
        int tied = -1;

        o->ast_type = N(en)->ty;
        for (const char *p = cs; *p; p++)
            if (*p >= '0' && *p <= '9')
                tied = atoi(p);
        if (tied >= 0) {
            if (static_cast<uint32_t>(tied) >= a->nout ||
                plan[tied].kind != A64_ASM_OPERAND_REGISTER || plan[tied].inout)
                virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
            codegen_value v = virbuild_walk_value_emit(e, en);

            o->kind = A64_ASM_OPERAND_REGISTER;
            o->value = virbuild_walker_value_get(e, &v, plan[tied].type);
            if (v.kind == CODEGEN_VALUE_REGISTER)
                virbuild_tfree(e, v.register_number);
            o->reg = static_cast<uint8_t>(tied); /* (the output's: below) */
            o->inout = true;
            continue;
        }
        if (mem_ok && !reg_ok && !strpbrk(cs, "inIJKLMNZ")) {
            if (N(en)->op == cc::AST_NODE_CAST &&
                N(en)->aux == cc::AST_CAST_ARRAY_DECAY)
                en = N(en)->a; /* an array as a memory operand: the array */
            codegen_lvalue l = virbuild_walk_lvalue_emit(e, en);
            int r = virbuild_laddr(e, &l);

            o->kind = A64_ASM_OPERAND_MEMORY;
            o->value = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);
            virbuild_tfree(e, r);
            continue;
        }
        codegen_value v = virbuild_walk_value_emit(e, en);
        if (v.kind != CODEGEN_VALUE_CONSTANT &&
            v.kind != CODEGEN_VALUE_ADDRESS && !reg_ok && !mem_ok &&
            strpbrk(cs, "iInJKLMN") &&
            codegen_type_is_integer(c, o->ast_type)) {
            /* not a constant expression, but every bit known (clang: LLVM's known bits) */
            uint64_t known, bits;
            int w = static_cast<int>(codegen_type_size(c, o->ast_type)) * 8;
            uint64_t all = ~0ull;
            if (w < 64)
                all = (1ull << w) - 1;

            codegen_expression_known_bits(e, en, &known, &bits);
            if (w && w <= 64 && known == all) {
                if (v.kind == CODEGEN_VALUE_REGISTER)
                    virbuild_tfree(e, v.register_number);
                v = codegen_value_constant(codegen_integer_truncate(
                    c, static_cast<i128>(bits), o->ast_type));
            }
        }
        if (v.kind == CODEGEN_VALUE_CONSTANT && v.integer == 0 &&
            strchr(cs, 'Z')) {
            o->kind = A64_ASM_OPERAND_ZERO;
            o->value = virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0);
            o->reg = vir::VIR_REGISTER_NONE;
            continue;
        }
        if ((v.kind == CODEGEN_VALUE_CONSTANT ||
             v.kind == CODEGEN_VALUE_ADDRESS) &&
            asm_immediate_fits(cs, &v)) {
            o->kind = A64_ASM_OPERAND_IMMEDIATE;
            uint32_t ty = vir::VIR_TYPE_I64;
            if (v.kind == CODEGEN_VALUE_ADDRESS)
                ty = vir::VIR_TYPE_PTR;
            o->value = virbuild_walker_value_get(e, &v, ty);
            o->reg = vir::VIR_REGISTER_NONE;
            continue;
        }
        if (!reg_ok)
            virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
        uint32_t ty = asm_integer_type(e, o->ast_type);
        if (ty == vir::VIR_TYPE_VOID)
            virbuild_fail(e, VIRBUILD_FAILURE(inline_assembly));
        o->kind = A64_ASM_OPERAND_REGISTER;
        o->value = virbuild_walker_value_get(e, &v, ty);
        if (v.kind == CODEGEN_VALUE_REGISTER)
            virbuild_tfree(e, v.register_number);
        int r = asm_register_variable(e, en);
        if (r >= 0)
            o->reg = static_cast<uint8_t>(r);
        else
            o->reg = vir::VIR_REGISTER_NONE;
    }
    /* registers: every operand its own, the register variables' as bound */
    for (uint32_t i = 0; i < nops; i++) {
        AsmPlan *o = &plan[i];

        if (o->kind == A64_ASM_OPERAND_REGISTER && i >= a->nout && o->inout)
            continue; /* (a tied input: its output's) */
        if ((o->kind == A64_ASM_OPERAND_REGISTER ||
             o->kind == A64_ASM_OPERAND_MEMORY) &&
            o->reg == vir::VIR_REGISTER_NONE)
            o->reg = asm_register_take(e, &used);
        else if (o->kind == A64_ASM_OPERAND_MEMORY)
            o->reg = asm_register_take(e, &used);
    }
    for (uint32_t i = a->nout; i < nops; i++)
        if (plan[i].kind == A64_ASM_OPERAND_REGISTER && plan[i].inout)
            plan[i].reg = plan[plan[i].reg].reg;
    /* the operand list (preir.h) */
    uint32_t nreg = 0, nin = 0;
    for (uint32_t i = 0; i < a->nout; i++) {
        if (plan[i].kind == A64_ASM_OPERAND_REGISTER) {
            nreg++;
            clobbered_integer |= 1u << plan[i].reg;
            if (plan[i].inout)
                nin++;
        } else {
            nin++;
        }
    }
    nin += a->nin;
    /* asm goto: a register output goes through a slot, its register an
       in-out operand (its value 0 unless it is one) and the slot's address
       another, which the lowering stores it to on every way out */
    bool slots = a->nlabel && nreg;
    if (slots) {
        for (uint32_t i = 0; i < a->nout; i++) {
            AsmPlan *o = &plan[i];

            if (o->kind != A64_ASM_OPERAND_REGISTER)
                continue;
            o->slot = virbuild_walk_slot_permanent(e, 8, 8);
            codegen_lvalue at = {
                .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = o->slot};
            int r = virbuild_laddr(e, &at);
            o->slot_address = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);
            virbuild_tfree(e, r);
            o->slot_reg = asm_register_take(e, &used);
            if (!o->inout) {
                uint32_t ty = o->type;
                if (ty == vir::VIR_TYPE_PTR)
                    ty = vir::VIR_TYPE_I64;
                o->value = virbuild_constant_integer(e, ty, 0);
                nin++;
            }
            nin++;
        }
        nreg = 0;
    }
    uint32_t *words = static_cast<uint32_t *>(
        __builtin_alloca((4 + nreg + nin) * sizeof(uint32_t)));
    uint32_t *values = static_cast<uint32_t *>(
        __builtin_alloca((3 + nin + a->nlabel) * sizeof(uint32_t)));
    uint32_t nw = 0, nv = 0;
    words[nw++] = nreg;
    words[nw++] = nin;
    values[nv++] = nin;
    for (uint32_t i = 0; i < a->nout; i++)
        if (plan[i].kind == A64_ASM_OPERAND_REGISTER && !slots)
            words[nw++] = vir_asm_descriptor(i, plan[i].reg, plan[i].kind);
    for (uint32_t i = 0; i < nops; i++) {
        AsmPlan *o = &plan[i];
        uint32_t d = vir_asm_descriptor(i, o->reg, o->kind);

        if (i < a->nout && o->kind == A64_ASM_OPERAND_REGISTER) {
            if (!o->inout && !slots)
                continue;
            d |= VIR_ASM_INOUT;
        }
        words[nw++] = d;
        values[nv++] = o->value;
        if (i < a->nout && o->kind == A64_ASM_OPERAND_REGISTER && slots) {
            words[nw++] =
                vir_asm_descriptor(i, o->slot_reg, A64_ASM_OPERAND_OUTPUT_SLOT);
            values[nv++] = o->slot_address;
        }
    }
    words[nw++] = clobbered_integer;
    words[nw++] = clobbered_float;
    uint32_t type = vir::VIR_TYPE_VOID;
    if (nreg == 1) {
        for (uint32_t i = 0; i < a->nout; i++)
            if (plan[i].kind == A64_ASM_OPERAND_REGISTER)
                type = plan[i].type;
    } else if (nreg > 1) {
        type = vir::VIR_TYPE_MULTI;
    }
    if (a->nlabel) {
        asm_goto_terminate(e, index, words, nw, values, nv, plan);
        for (uint32_t i = 0; i < a->nout; i++)
            if (plan[i].kind == A64_ASM_OPERAND_REGISTER &&
                plan[i].lvalue.kind == CODEGEN_LVALUE_REGISTER)
                virbuild_tfree(e, plan[i].lvalue.register_number);
        return true;
    }
    uint32_t b = virbuild_extra_append(e, words, nw);
    uint32_t vs = virbuild_extra_append(e, values, nv);
    uint32_t x =
        virbuild_insn_append(e, vir::VIR_OP_ASM, type, 0, index, b, vs);
    virbuild_store_table_clear(e, true);
    /* the results, then into their outputs */
    uint32_t k = 0;
    int *names = static_cast<int *>(__builtin_alloca((nreg + 1) * sizeof(int)));
    for (uint32_t i = 0; i < a->nout; i++) {
        if (plan[i].kind != A64_ASM_OPERAND_REGISTER)
            continue;
        uint32_t v = x;
        if (nreg > 1)
            v = virbuild_insn_append(e, vir::VIR_OP_PROJ, plan[i].type, 0, x, k,
                                     0);
        names[k] = virbuild_treg(e);
        virbuild_register_write(e, names[k], v);
        k++;
    }
    k = 0;
    for (uint32_t i = 0; i < a->nout; i++) {
        AsmPlan *o = &plan[i];

        if (o->kind != A64_ASM_OPERAND_REGISTER)
            continue;
        virbuild_walk_lvalue_store_register(e, &o->lvalue, o->ast_type,
                                            names[k]);
        virbuild_tfree(e, names[k]);
        if (o->lvalue.kind == CODEGEN_LVALUE_REGISTER)
            virbuild_tfree(e, o->lvalue.register_number);
        k++;
    }
    return true;
}

} // namespace codegen
