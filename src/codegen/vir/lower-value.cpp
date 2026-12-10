/* The walker's lowering interface for values: conversions, registers, integer and floating point operations. */
#include <array>
#include <bit>
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "../../arch/x64/codegen/x64-internal.h"
#include "common/span.h"

/* ---------------- conversions ---------------- */

/* v = add base, (mul index, 1|2|4|8) (or shl by 0-3) in block b: a copy of the two
   instructions appended to b, the copy of the add returned; 0 when v is not of that form */
namespace codegen
{

static uint32_t virbuild_scaled_address_clone(CodegenContext *e, uint32_t b,
                                              uint32_t v)
{
    VirbuildContext *V = e->vir_builder;
    const vir::Insn add = V->insns[v].insn;

    if (add.op != vir::Op::Add || add.type != vir::Type::I64 ||
        V->insns[add.b].block != b)
        return 0;
    const vir::Insn scale = V->insns[add.b].insn;
    /* (the opcode first: only a mul or shl has a value as its second operand) */
    if ((scale.op != vir::Op::Mul && scale.op != vir::Op::Shl) ||
        scale.type != vir::Type::I64)
        return 0;
    const vir::Insn k = V->insns[scale.b].insn;
    if (k.op != vir::Op::Iconst || k.c)
        return 0;
    bool fits;
    if (scale.op == vir::Op::Mul) {
        fits = k.b == 1 || k.b == 2 || k.b == 4 || k.b == 8;
    } else {
        fits = k.b <= 3;
    }
    if (!fits)
        return 0;
    uint32_t m = virbuild_block_insn_append(e, b, scale.op, scale.type,
                                            scale.flags, scale.a, scale.b, 0);
    return virbuild_block_insn_append(e, b, vir::Op::Add, add.type, add.flags,
                                      add.a, m, 0);
}

} // namespace codegen

VPRIV uint32_t virbuild_value_convert_in_block(CodegenContext *e, uint32_t b,
                                               uint32_t v, vir::Type to)
{
    VirbuildContext *V = e->vir_builder;
    vir::Type from = V->insns[v].insn.type;

    if (from == to)
        return v;
    if (V->insns[v].insn.op == vir::Op::Iconst && to != vir::Type::F32 &&
        to != vir::Type::F64) {
        uint64_t x = V->insns[v].insn.b |
                     static_cast<uint64_t>(V->insns[v].insn.c) << 32;

        int64_t selected;
        if (to == vir::Type::I32) {
            selected = static_cast<int64_t>(static_cast<uint32_t>(x));
        } else {
            selected = static_cast<int64_t>(x);
        }
        return virbuild_constant_integer(e, to, selected);
    }
#define I(op, t, fl, a) virbuild_block_insn_append(e, b, op, t, fl, a, 0, 0)
    switch (vir::type_pair(from, to)) {
    case vir::type_pair(vir::Type::I32, vir::Type::I64):
        return I(vir::Op::Ext, vir::Type::I64, 2, v);
    case vir::type_pair(vir::Type::I64, vir::Type::I32):
        return I(vir::Op::Trunc, vir::Type::I32, 0, v);
    case vir::type_pair(vir::Type::Ptr, vir::Type::I64):
        return I(vir::Op::P2i, vir::Type::I64, 0, v);
    case vir::type_pair(vir::Type::I64, vir::Type::Ptr): {
        /* (the same address again in its block, y[i] += x's load and store: the i2p made
           for the first, so one register holds it, not a copy for each) */
        if (V->insns[v].block == b) {
            uint32_t k = V->insns[v].next;

            for (int n = 0; k && n < 32; n++, k = V->insns[k].next)
                if (V->insns[k].insn.op == vir::Op::I2p &&
                    V->insns[k].insn.a == v) {
                    /* base + index * 1, 2, 4 or 8: the computation again for this access,
                       from the same base and index, so the lowering makes each access one
                       operand, (%rax,%rcx,8), with no lea of the address held between */
                    if (uint32_t clone =
                            codegen::virbuild_scaled_address_clone(e, b, v))
                        return I(vir::Op::I2p, vir::Type::Ptr, 0, clone);
                    return k;
                }
        }
        return I(vir::Op::I2p, vir::Type::Ptr, 0, v);
    }
    case vir::type_pair(vir::Type::I32, vir::Type::Ptr):
        return I(vir::Op::I2p, vir::Type::Ptr, 0,
                 I(vir::Op::Ext, vir::Type::I64, 2, v));
    case vir::type_pair(vir::Type::Ptr, vir::Type::I32):
        return I(vir::Op::Trunc, vir::Type::I32, 0,
                 I(vir::Op::P2i, vir::Type::I64, 0, v));
    case vir::type_pair(vir::Type::I32, vir::Type::F32):
    case vir::type_pair(vir::Type::I64, vir::Type::F64):
    case vir::type_pair(vir::Type::F32, vir::Type::I32):
    case vir::type_pair(vir::Type::F64, vir::Type::I64):
        return I(vir::Op::Bitcast, to, 0, v);
    case vir::type_pair(vir::Type::Ptr,
                        vir::Type::F64): /* (a pointer in a 64-bit vector) */
        return I(vir::Op::Bitcast, vir::Type::F64, 0,
                 I(vir::Op::P2i, vir::Type::I64, 0, v));
    case vir::type_pair(vir::Type::F64, vir::Type::Ptr):
        return I(vir::Op::I2p, vir::Type::Ptr, 0,
                 I(vir::Op::Bitcast, vir::Type::I64, 0, v));
    case vir::type_pair(vir::Type::I64, vir::Type::F32):
        return I(vir::Op::Bitcast, vir::Type::F32, 0,
                 I(vir::Op::Trunc, vir::Type::I32, 0, v));
    case vir::type_pair(vir::Type::F32, vir::Type::I64):
        return I(vir::Op::Ext, vir::Type::I64, 2,
                 I(vir::Op::Bitcast, vir::Type::I32, 0, v));
    default:
        break;
    }
#undef I
    snprintf(V->failure_detail, sizeof V->failure_detail, "type %u read as %u",
             static_cast<unsigned>(from), static_cast<unsigned>(to));
    virbuild_fail(e, VIRBUILD_FAILURE(value_type_mismatch));
}

VPRIV uint32_t virbuild_value_convert(CodegenContext *e, uint32_t v,
                                      vir::Type to)
{
    return virbuild_value_convert_in_block(e, e->vir_builder->current_block, v,
                                           to);
}

/* name r's value as type ty */
VPRIV uint32_t virbuild_register_read(CodegenContext *e, int r, vir::Type ty)
{
    if (r < 0 || r >= VIRBUILD_REGISTER_NONE)
        virbuild_fail(e, VIRBUILD_FAILURE(no_such_register));
    return virbuild_value_convert(
        e,
        virbuild_variable_read(e, static_cast<uint32_t>(r),
                               e->vir_builder->current_block, ty),
        ty);
}

VPRIV uint32_t virbuild_register_read_raw(CodegenContext *e,
                                          int r) /* name r's value as it is */
{
    VirbuildContext *V = e->vir_builder;
    uint32_t *d = virbuild_variable_slot(e, V->current_block,
                                         static_cast<uint32_t>(r), false);

    if (d)
        return *d;
    vir::Type selected = V->register_types[r];
    if (selected != vir::Type::Void) {
        /* (written in an earlier block, an inlined call's: its type) */
    } else if (r >= VIRBUILD_FLOAT_REGISTER_FIRST) {
        selected = vir::Type::F64;
    } else {
        selected = vir::Type::I64;
    }
    return virbuild_variable_read(e, static_cast<uint32_t>(r), V->current_block,
                                  selected);
}

VPRIV void virbuild_register_write(CodegenContext *e, int r, uint32_t v)
{
    if (r < 0 || r >= VIRBUILD_REGISTER_NONE)
        virbuild_fail(e, VIRBUILD_FAILURE(no_such_register));
    if (r >= VIRBUILD_FLOAT_REGISTER_FIRST)
        e->vir_builder->float_products[r - VIRBUILD_FLOAT_REGISTER_FIRST] = 0;
    e->vir_builder->register_types[r] = virbuild_value_type(e, v);
    virbuild_variable_write(e, static_cast<uint32_t>(r),
                            e->vir_builder->current_block, v);
}

VPRIV vir::Type virbuild_integer_type(int size)
{
    if (size == 8) {
        return vir::Type::I64;
    } else {
        return vir::Type::I32;
    }
}

/* a walker value as a VIR value of type ty */
VPRIV uint32_t virbuild_walker_value_get(CodegenContext *e,
                                         const CodegenValue *v, vir::Type ty)
{
    switch (v->kind) {
    case CodegenValueConstant:
        if (ty == vir::Type::F32 || ty == vir::Type::F64)
            virbuild_fail(e, VIRBUILD_FAILURE(integer_constant_as_float));
        return virbuild_constant_integer(e, ty,
                                         static_cast<int64_t>(v->integer));
    case CodegenValueAddress: {
        uint32_t a = virbuild_constant_make(
            e, vir::Op::Symaddr, vir::Type::Ptr, v->reference,
            static_cast<uint32_t>(static_cast<uint64_t>(v->integer)),
            static_cast<uint32_t>(static_cast<uint64_t>(v->integer) >> 32));

        codegen_reference_note(e, v->reference);
        return virbuild_value_convert(e, a, ty);
    }
    case CodegenValueRegister:
        return virbuild_register_read(e, v->register_number, ty);
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_value_kind));
    }
}

/* the type a value of the walker's has (CODEGEN_VALUE_REGISTER: its name's current value's) */
static vir::Type virbuild_walker_value_type(CodegenContext *e,
                                            const CodegenValue *v)
{
    if (v->kind == CodegenValueAddress)
        return vir::Type::Ptr;
    if (v->kind == CodegenValueRegister)
        return virbuild_value_type(
            e, virbuild_register_read_raw(e, v->register_number));
    return vir::Type::I64;
}

/* ---------------- registers ---------------- */

VPRIV int virbuild_treg(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    for (int w = 0; w < 3; w++)
        if (~V->live_names[w]) {
            int k = std::countr_zero(~V->live_names[w]);

            V->live_names[w] |= 1ull << k;
            return w * 64 + k;
        }
    virbuild_fail(e, VIRBUILD_FAILURE(out_of_names));
}

VPRIV int virbuild_ftreg(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    for (int r = VIRBUILD_FLOAT_REGISTER_FIRST; r < VIRBUILD_REGISTER_NONE; r++)
        if (!(V->live_float_names >> (r - VIRBUILD_FLOAT_REGISTER_FIRST) & 1)) {
            V->live_float_names |= 1ull << (r - VIRBUILD_FLOAT_REGISTER_FIRST);
            return r;
        }
    virbuild_fail(e, VIRBUILD_FAILURE(out_of_float_names));
}

VPRIV void virbuild_tfree(CodegenContext *e, int r)
{
    VirbuildContext *V = e->vir_builder;

    if (r >= 0 && r < VIRBUILD_FLOAT_REGISTER_FIRST)
        V->live_names[r / 64] &= ~(1ull << (r % 64));
    else if (r >= VIRBUILD_FLOAT_REGISTER_FIRST && r < VIRBUILD_REGISTER_NONE)
        V->live_float_names &= ~(1ull << (r - VIRBUILD_FLOAT_REGISTER_FIRST));
}

VPRIV void virbuild_tkeep(CodegenContext *e, int r)
{
    VirbuildContext *V = e->vir_builder;

    if (r >= 0 && r < VIRBUILD_FLOAT_REGISTER_FIRST)
        V->live_names[r / 64] |= 1ull << (r % 64);
    else if (r >= VIRBUILD_FLOAT_REGISTER_FIRST && r < VIRBUILD_REGISTER_NONE)
        V->live_float_names |= 1ull << (r - VIRBUILD_FLOAT_REGISTER_FIRST);
}

VPRIV int virbuild_nfree(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    return 192 - std::popcount(V->live_names[0]) -
           std::popcount(V->live_names[1]) - std::popcount(V->live_names[2]);
}

VPRIV int virbuild_nffree(CodegenContext *e)
{
    return 63 - std::popcount(
                    static_cast<uint64_t>(e->vir_builder->live_float_names));
}

VPRIV void virbuild_mov(CodegenContext *e, int rd, int rs)
{
    if (rd == rs)
        return;
    virbuild_register_write(e, rd, virbuild_register_read_raw(e, rs));
}

VPRIV int virbuild_toreg(CodegenContext *e, CodegenValue *v)
{
    int r;

    if (v->kind == CodegenValueRegister)
        return v->register_number;
    r = virbuild_treg(e);
    vir::Type selected;
    if (v->kind == CodegenValueAddress) {
        selected = vir::Type::Ptr;
    } else {
        selected = vir::Type::I64;
    }
    virbuild_register_write(e, r, virbuild_walker_value_get(e, v, selected));
    *v = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                     .register_number = (uint8_t)r);
    return r;
}

/* a result's name: a's if a is in an integer name, else a new one; b's freed */
VPRIV int virbuild_result_register_pick(CodegenContext *e,
                                        const CodegenValue *a,
                                        const CodegenValue *b)
{
    int r;
    if (a->kind == CodegenValueRegister &&
        a->register_number < VIRBUILD_FLOAT_REGISTER_FIRST) {
        r = static_cast<int>(a->register_number);
    } else {
        r = virbuild_treg(e);
    }

    if (b && b->kind == CodegenValueRegister && b->register_number != r)
        virbuild_tfree(e, b->register_number);
    return r;
}

/* ---------------- integer operations ---------------- */

VPRIV CodegenValue virbuild_umulhi(CodegenContext *e, CodegenValue a,
                                   CodegenValue b)
{
    uint32_t x = virbuild_walker_value_get(e, &a, vir::Type::I64),
             y = virbuild_walker_value_get(e, &b, vir::Type::I64);
    int r = virbuild_result_register_pick(e, &a, &b);

    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Umulhi, vir::Type::I64, 0, x, y, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_smulhi(CodegenContext *e, CodegenValue a,
                                   CodegenValue b)
{
    uint32_t x = virbuild_walker_value_get(e, &a, vir::Type::I64),
             y = virbuild_walker_value_get(e, &b, vir::Type::I64);
    int r = virbuild_result_register_pick(e, &a, &b);

    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Smulhi, vir::Type::I64, 0, x, y, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_bin(CodegenContext *e, int op, int size, bool sgn,
                                CodegenValue a, CodegenValue b)
{
    vir::Type ty = virbuild_integer_type(size), at, bt;
    vir::Op vop;
    uint32_t x, y;
    int r;

    at = virbuild_walker_value_type(e, &a),
    bt = virbuild_walker_value_type(e, &b);
    if (size == 8 && (op == lex::LexTokenPlus || op == lex::LexTokenMinus) &&
        (at == vir::Type::Ptr || bt == vir::Type::Ptr)) {
        /* pointer arithmetic */
        if (op == lex::LexTokenPlus && at != vir::Type::Ptr) {
            CodegenValue t = a;

            a = b, b = t;
            at = vir::Type::Ptr, bt = virbuild_walker_value_type(e, &b);
        }
        if (at == vir::Type::Ptr &&
            !(op == lex::LexTokenMinus && bt == vir::Type::Ptr)) {
            x = virbuild_walker_value_get(e, &a, vir::Type::Ptr);
            y = virbuild_walker_value_get(e, &b, vir::Type::I64);
            if (op == lex::LexTokenMinus) {
                if (b.kind == CodegenValueConstant) {
                    y = virbuild_constant_integer(
                        e, vir::Type::I64, -static_cast<int64_t>(b.integer));
                } else {
                    y = virbuild_insn_append(e, vir::Op::Neg, vir::Type::I64, 0,
                                             y, 0, 0);
                }
            }
            r = virbuild_result_register_pick(e, &a, &b);
            virbuild_register_write(e, r,
                                    virbuild_insn_append(e, vir::Op::Ptradd,
                                                         vir::Type::Ptr, 0, x,
                                                         y, 0));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = (uint8_t)r);
        }
        if (op == lex::LexTokenMinus && at == vir::Type::Ptr &&
            bt == vir::Type::Ptr) {
            x = virbuild_walker_value_get(e, &a, vir::Type::Ptr);
            y = virbuild_walker_value_get(e, &b, vir::Type::Ptr);
            r = virbuild_result_register_pick(e, &a, &b);
            virbuild_register_write(e, r,
                                    virbuild_insn_append(e, vir::Op::Psub,
                                                         vir::Type::I64, 0, x,
                                                         y, 0));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = (uint8_t)r);
        }
    }
    switch (op) {
    case lex::LexTokenPlus:
        vop = vir::Op::Add;
        break;
    case lex::LexTokenMinus:
        vop = vir::Op::Sub;
        break;
    case lex::LexTokenStar:
        vop = vir::Op::Mul;
        break;
    case lex::LexTokenSlash: {
        if (sgn) {
            vop = vir::Op::Sdiv;
        } else {
            vop = vir::Op::Udiv;
        }
    } break;
    case lex::LexTokenPercent: {
        if (sgn) {
            vop = vir::Op::Srem;
        } else {
            vop = vir::Op::Urem;
        }
    } break;
    case lex::LexTokenAmpersand:
        vop = vir::Op::And;
        break;
    case lex::LexTokenPipe:
        vop = vir::Op::Or;
        break;
    case lex::LexTokenCaret:
        vop = vir::Op::Xor;
        break;
    case lex::LexTokenLessLess:
        vop = vir::Op::Shl;
        break;
    case lex::LexTokenGreaterGreater: {
        if (sgn) {
            vop = vir::Op::Ashr;
        } else {
            vop = vir::Op::Lshr;
        }
    } break;
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_operator));
    }
    uint8_t fl;
    if (sgn && !e->unit->options->wrapv &&
        (vop == vir::Op::Add || vop == vir::Op::Sub || vop == vir::Op::Mul)) {
        fl = vir::VirInsnFlagNsw;
    } else {
        fl = 0;
    }
    if (vop == vir::Op::Mul && (fl & vir::VirInsnFlagNsw) &&
        (size == 4 || size == 8) && b.kind == CodegenValueConstant &&
        b.integer > 0 && b.integer <= (size == 4 ? INT32_MAX : INT64_MAX) &&
        !(static_cast<uint64_t>(b.integer) &
          (static_cast<uint64_t>(b.integer) - 1))) {
        vop = vir::Op::Shl;
        b.integer = std::countr_zero(
            static_cast<uint64_t>(static_cast<uint64_t>(b.integer)));
    }
    if ((vop == vir::Op::Shl || vop == vir::Op::Ashr || vop == vir::Op::Lshr) &&
        b.kind == CodegenValueConstant)
        b.integer &= size * 8 - 1;
    if (a.kind == CodegenValueConstant && b.kind == CodegenValueConstant &&
        vop != vir::Op::Sdiv && vop != vir::Op::Udiv && vop != vir::Op::Srem &&
        vop != vir::Op::Urem) {
        /* (the walker folds; what reaches here is rare) */
    }
    x = virbuild_walker_value_get(e, &a, ty);
    y = virbuild_walker_value_get(e, &b, ty);
    r = virbuild_result_register_pick(e, &a, &b);
    /* signed +, -, *: overflow is undefined (not under -fwrapv), which is what makes an index linear */
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, vop, ty, fl, x, y, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_un(CodegenContext *e, int op, int size,
                               CodegenValue a)
{
    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_result_register_pick(e, &a, nullptr);

    vir::Op selected;
    if (op == lex::LexTokenMinus) {
        selected = vir::Op::Neg;
    } else {
        selected = vir::Op::Not;
    }
    virbuild_register_write(e, r,
                            virbuild_insn_append(e, selected, ty, 0, x, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV void virbuild_ext(CodegenContext *e, int r, int from, bool sgn)
{
    uint32_t v;

    if (from >= 8)
        return;
    v = virbuild_register_read_raw(e, r);
    if (e->vir_builder->insns[v].insn.op ==
        vir::Op::Iconst) { /* a constant: folded */
        uint64_t x = e->vir_builder->insns[v].insn.b |
                     static_cast<uint64_t>(e->vir_builder->insns[v].insn.c)
                         << 32;
        int sh = 64 - 8 * from;

        if (sgn) {
            x = static_cast<uint64_t>(static_cast<int64_t>(x << sh) >> sh);
        } else {
            x = x << sh >> sh;
        }
        vir::Type selected;
        if (!sgn && from == 4) {
            selected = vir::Type::I32;
        } else {
            selected = vir::Type::I64;
        }
        virbuild_register_write(
            e, r,
            virbuild_constant_integer(e, selected, static_cast<int64_t>(x)));
        return;
    }
    if (from == 4 && !sgn) {
        virbuild_register_write(e, r,
                                virbuild_value_convert(e, v, vir::Type::I32));
        return;
    }
    if (virbuild_value_type(e, v) == vir::Type::Ptr)
        v = virbuild_value_convert(e, v, vir::Type::I64);
    if (virbuild_value_type(e, v) == vir::Type::I32 &&
        from == 4) { /* sign extension of an i32 */
        virbuild_register_write(
            e, r,
            virbuild_insn_append(e, vir::Op::Ext, vir::Type::I64,
                                 2 | vir::VirInsnFlagMs, v, 0, 0));
        return;
    }
    if (virbuild_value_type(e, v) == vir::Type::F32 ||
        virbuild_value_type(e, v) == vir::Type::F64)
        virbuild_fail(e, VIRBUILD_FAILURE(float_extension));
    /* narrow: the result as wide as the operand (an i32 with a zero upper half, or i64 for a sign) */
    if (sgn)
        v = virbuild_value_convert(e, v, vir::Type::I64);
    virbuild_register_write(
        e, r,
        virbuild_insn_append(
            e, vir::Op::Ext, virbuild_value_type(e, v),
            virbuild_integer_log2(static_cast<uint64_t>(from)) |
                (sgn ? vir::VirInsnFlagMs : 0),
            v, 0, 0));
}

VPRIV uint32_t virbuild_integer_condition_code(int op, bool sgn)
{
    switch (op) {
    case lex::LexTokenEqualEqual:
        return 0;
    case lex::LexTokenExclamationEqual:
        return 1;
    case lex::LexTokenLess: {
        if (sgn) {
            return 2;
        } else {
            return 6;
        }
    }
    case lex::LexTokenLessEqual: {
        if (sgn) {
            return 3;
        } else {
            return 7;
        }
    }
    case lex::LexTokenGreater: {
        if (sgn) {
            return 4;
        } else {
            return 8;
        }
    }
    default: {
        if (sgn) {
            return 5;
        } else {
            return 9;
        }
    }
    }
}

static uint32_t virbuild_integer_compare(CodegenContext *e, int op, int size,
                                         bool sgn, CodegenValue *a,
                                         CodegenValue *b)
{
    vir::Type ty = virbuild_integer_type(size);
    uint32_t x, y;

    if (size == 8 && !sgn &&
        virbuild_walker_value_type(e, a) == vir::Type::Ptr &&
        virbuild_walker_value_type(e, b) == vir::Type::Ptr)
        ty = vir::Type::Ptr;
    x = virbuild_walker_value_get(e, a, ty);
    y = virbuild_walker_value_get(e, b, ty);
    return virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                virbuild_integer_condition_code(op, sgn), x, y,
                                0);
}

VPRIV CodegenValue virbuild_cmp(CodegenContext *e, int op, int size, bool sgn,
                                CodegenValue a, CodegenValue b)
{
    uint32_t c = virbuild_integer_compare(e, op, size, sgn, &a, &b);
    int r = virbuild_result_register_pick(e, &a, &b);

    virbuild_register_write(e, r, c);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

/* to lbl if c (an i32 or i64) is nonzero, else on */
VPRIV void virbuild_branch_if(CodegenContext *e, uint32_t c, uint32_t lbl,
                              bool nz)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t t = virbuild_label_block(e, lbl), f = virbuild_block_new(e);

    uint32_t selected;
    if (nz) {
        selected = t;
    } else {
        selected = f;
    }
    uint32_t selected_2;
    if (nz) {
        selected_2 = f;
    } else {
        selected_2 = t;
    }
    V->blocks[V->current_block].terminator =
        virbuild_preir_insn_add(e, vir::Op::Brif, vir::Type::Void, 0, c,
                                selected, selected_2, V->current_block);
    V->current_block = f;
    /* (the fallthrough's only predecessor is this block: the store table stays valid) */
    V->blocks[f].falls_through = 1;
}

VPRIV void virbuild_cmpbr(CodegenContext *e, int op, int size, bool sgn,
                          CodegenValue a, CodegenValue b, uint32_t lbl)
{
    uint32_t c = virbuild_integer_compare(e, op, size, sgn, &a, &b);

    if (a.kind == CodegenValueRegister)
        virbuild_tfree(e, a.register_number);
    if (b.kind == CodegenValueRegister)
        virbuild_tfree(e, b.register_number);
    virbuild_branch_if(e, c, lbl, true);
}

VPRIV void virbuild_brz(CodegenContext *e, CodegenValue a, int size, bool nz,
                        uint32_t lbl)
{
    vir::Type t = virbuild_walker_value_type(e, &a);
    uint32_t c;

    if (t == vir::Type::Ptr)
        c = virbuild_insn_append(
            e, vir::Op::Icmp, vir::Type::I32, 1,
            virbuild_walker_value_get(e, &a, vir::Type::Ptr),
            virbuild_constant_integer(e, vir::Type::Ptr, 0), 0);
    else
        c = virbuild_walker_value_get(e, &a, virbuild_integer_type(size));
    if (a.kind == CodegenValueRegister)
        virbuild_tfree(e, a.register_number);
    virbuild_branch_if(e, c, lbl, nz);
}

VPRIV void virbuild_switch_bitset(CodegenContext *e, int r, int size,
                                  const EmSwitchBitsetRecipe *recipe,
                                  uint32_t target, uint32_t dflt)
{
    vir::Type ty = virbuild_integer_type(size);
    uint32_t index = virbuild_register_read(e, r, ty);
    vir::Type mask_ty = virbuild_integer_type(recipe->bits / 8);
    if (recipe->lo)
        index = virbuild_insn_append(
            e, vir::Op::Sub, ty, 0, index,
            virbuild_constant_integer(e, ty, static_cast<int64_t>(recipe->lo)),
            0);
    /* Compare at the selector width before narrowing the shift count. */
    uint32_t inside = virbuild_insn_append(
        e, vir::Op::Icmp, vir::Type::I32,
        virbuild_integer_condition_code(lex::LexTokenLessEqual, false), index,
        virbuild_constant_integer(e, ty, recipe->span), 0);
    virbuild_branch_if(e, inside, dflt, false);
    uint32_t count = virbuild_value_convert(e, index, mask_ty);
    uint32_t member = virbuild_insn_append(
        e, vir::Op::Lshr, mask_ty, 0,
        virbuild_constant_integer(e, mask_ty,
                                  static_cast<int64_t>(recipe->mask)),
        count, 0);
    member = virbuild_insn_append(e, vir::Op::And, mask_ty, 0, member,
                                  virbuild_constant_integer(e, mask_ty, 1), 0);
    virbuild_branch_if(e, member, target, true);
    virbuild_jump(e, dflt);
}

static int virbuild_switch_case_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const uint64_t *>(a),
               *y = static_cast<const uint64_t *>(b);

    if (x[0] < y[0]) {
        return -1;
    } else {
        return static_cast<int>(x[0] > y[0]);
    }
}

VPRIV void virbuild_switch_table(CodegenContext *e, int r, int size,
                                 const EmSwitchCase *cases, uint32_t n,
                                 uint32_t dflt)
{
    VirbuildContext *V = e->vir_builder;
    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = virbuild_register_read(e, r, ty), st = 3, m = 0;
    if (size == 8)
        st = 5;
    uint64_t mask = size == 8 ? ~0ull : 0xffffffffull,
             *c3 = static_cast<uint64_t *>(
                 malloc(static_cast<size_t>(2 * n + 1) * 3 * sizeof(uint64_t)));
    uint32_t o;

    if (!c3)
        virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    /* VIR's cases are unsigned and sorted: a range across the sign splits in two */
    for (auto &entry : common::vspan(cases, n)) {
        uint64_t lo = static_cast<uint64_t>(entry.lo) & mask,
                 hi = static_cast<uint64_t>(entry.hi) & mask,
                 t = virbuild_label_block(e, entry.target);

        if (lo > hi) {
            c3[3 * m] = lo, c3[3 * m + 1] = mask, c3[3 * m + 2] = t, m++;
            lo = 0;
        }
        c3[3 * m] = lo, c3[3 * m + 1] = hi, c3[3 * m + 2] = t, m++;
    }
    qsort(c3, m, 3 * sizeof *c3, virbuild_switch_case_compare);
    o = virbuild_extra_append(e, &m, 1);
    VIRBUILD_ARRAY_GROW(V->extra, V->extra_count, V->extra_capacity, m * st);
    for (uint32_t k = 0; k < m; k++) {
        uint64_t lo = c3[3 * k], hi = c3[3 * k + 1];
        uint32_t *w = &V->extra[V->extra_count];

        if (size == 8) {
            w[0] = static_cast<uint32_t>(lo),
            w[1] = static_cast<uint32_t>(lo >> 32),
            w[2] = static_cast<uint32_t>(hi),
            w[3] = static_cast<uint32_t>(hi >> 32);
        } else {
            w[0] = static_cast<uint32_t>(lo), w[1] = static_cast<uint32_t>(hi);
        }
        w[st - 1] = static_cast<uint32_t>(c3[3 * k + 2]);
        V->extra_count += st;
    }
    free(c3);
    virbuild_block_terminate(e, vir::Op::Switch, x,
                             virbuild_label_block(e, dflt), o, 0);
    e->is_reachable = false;
}

/* __int128 and _BitInt: not in 1.0 (SPEC 19) */
VPRIV bool virbuild_ldmem()
{
    return true;
}
VPRIV bool virbuild_i128mem()
{
    return true;
}
/* The walker represents an __int128 as the address of a 16-byte object, its arithmetic two
 * words (any target; a helper call: lower-call.cpp). */

VPRIV CodegenValue virbuild_wide_pack(CodegenContext *e, uint32_t lo,
                                      uint32_t hi)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 8,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};
    int q = virbuild_treg(e);
    virbuild_register_write(e, q, lo);
    virbuild_store(e, q, &at, 8);
    at.offset += 8;
    virbuild_register_write(e, q, hi);
    virbuild_store(e, q, &at, 8);
    virbuild_tfree(e, q);
    at.offset -= 8;
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(virbuild_laddr(e, &at)));
}

namespace codegen
{
VPRIV void virbuild_wide_unpack(CodegenContext *e, CodegenValue v,
                                uint32_t words[2])
{
    for (int k = 0; k < 2; k++) {
        if (v.kind == CodegenValueConstant) {
            words[k] = virbuild_constant_integer(
                e, vir::Type::I64,
                static_cast<int64_t>(static_cast<uint64_t>(
                    static_cast<U128>(v.integer) >> (k * 64))));
        } else {
            uint32_t ptr = virbuild_walker_value_get(e, &v, vir::Type::Ptr);
            if (k)
                ptr = virbuild_insn_append(
                    e, vir::Op::Ptradd, vir::Type::Ptr, 0, ptr,
                    virbuild_constant_integer(e, vir::Type::I64, 8), 0);
            words[k] = virbuild_insn_append(
                e, vir::Op::Load, vir::Type::I64,
                virbuild_memory_flags_make(8, 1, false), ptr, 0, 0);
        }
    }
    if (v.kind == CodegenValueRegister)
        virbuild_tfree(e, v.register_number);
}
} // namespace codegen
using codegen::virbuild_wide_unpack;

VPRIV CodegenValue virbuild_wconst(CodegenContext *e, I128 v)
{
    return virbuild_wide_pack(
        e,
        virbuild_constant_integer(
            e, vir::Type::I64, static_cast<int64_t>(static_cast<uint64_t>(v))),
        virbuild_constant_integer(e, vir::Type::I64,
                                  static_cast<int64_t>(static_cast<uint64_t>(
                                      static_cast<U128>(v) >> 64))));
}
VPRIV CodegenValue virbuild_wbitint(CodegenContext *e, CodegenValue v,
                                    unsigned bits, bool sgn)
{
    /* a _BitInt(65..127) in its 16-byte object: the high word extended
       from bit bits - 64, as x64_wbitint */
    if (bits >= 128)
        return v;
    if (bits <= 64)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_precise_integer));
    uint32_t w[2];
    virbuild_wide_unpack(e, v, w);
    uint32_t k = virbuild_constant_integer(e, vir::Type::I64, 128 - bits);
    uint32_t hi =
        virbuild_insn_append(e, vir::Op::Shl, vir::Type::I64, 0, w[1], k, 0);
    vir::Op op = vir::Op::Lshr;
    if (sgn)
        op = vir::Op::Ashr;
    hi = virbuild_insn_append(e, op, vir::Type::I64, 0, hi, k, 0);
    return virbuild_wide_pack(e, w[0], hi);
}
/* _BitInt wider than 128 bits (x86-64 System V; clang refuses them on
   arm64): the walker's value is the address of its object, n little-endian
   words, the top one extended past the width as x64_bignorm.  Arithmetic
   on the words in SSA; shifts through a padded frame slot, division a bit
   at a time in a loop over frame slots */
namespace
{
constexpr unsigned VIRBUILD_BIG_WORDS_MAX =
    128; /* (_BitInt(8192): its words in SSA) */

unsigned virbuild_big_word_count(CodegenContext *e, cc::AstQualifiedType t)
{
    unsigned n =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t)) / 8;
    if (!n || n > VIRBUILD_BIG_WORDS_MAX)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_precise_integer));
    return n;
}

/* the n words of v, an object's address or a constant (small, extended) */
void virbuild_big_words(CodegenContext *e, CodegenValue v, unsigned n,
                        uint32_t *w)
{
    if (v.kind == CodegenValueConstant) {
        I128 k = static_cast<I128>(v.integer);
        for (unsigned i = 0; i < n; i++) {
            uint64_t word = UINT64_MAX;
            if (i < 2)
                word = static_cast<uint64_t>(static_cast<U128>(k) >> (64 * i));
            else if (k >= 0)
                word = 0;
            w[i] = virbuild_constant_integer(e, vir::Type::I64,
                                             static_cast<int64_t>(word));
        }
        return;
    }
    uint32_t base = virbuild_walker_value_get(e, &v, vir::Type::Ptr);
    for (unsigned i = 0; i < n; i++) {
        uint32_t ptr = base;
        if (i)
            ptr = virbuild_insn_append(
                e, vir::Op::Ptradd, vir::Type::Ptr, 0, base,
                virbuild_constant_integer(e, vir::Type::I64, 8 * i), 0);
        w[i] = virbuild_insn_append(e, vir::Op::Load, vir::Type::I64,
                                    virbuild_memory_flags_make(8, 1, false),
                                    ptr, 0, 0);
    }
    if (v.kind == CodegenValueRegister)
        virbuild_tfree(e, v.register_number);
}

/* a new object of type t holding words w, the top one extended */
CodegenValue virbuild_big_pack(CodegenContext *e, cc::AstQualifiedType t,
                               uint32_t *w)
{
    cc::Context *c = e->compile_context;
    unsigned n = virbuild_big_word_count(e, t), rem = T(c, t)->n & 63;
    if (rem) {
        uint32_t k = virbuild_constant_integer(e, vir::Type::I64, 64 - rem);
        vir::Op op = vir::Op::Lshr;
        if (virbuild_walk_type_is_signed(c, t))
            op = vir::Op::Ashr;
        w[n - 1] = virbuild_insn_append(e, op, vir::Type::I64, 0,
                                        virbuild_insn_append(e, vir::Op::Shl,
                                                             vir::Type::I64, 0,
                                                             w[n - 1], k, 0),
                                        k, 0);
    }
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 8,
                        .offset = virbuild_walk_slot_temporary(e, 8 * n, 8)};
    int q = virbuild_treg(e);
    for (unsigned i = 0; i < n; i++) {
        virbuild_register_write(e, q, w[i]);
        virbuild_store(e, q, &at, 8);
        at.offset += 8;
    }
    virbuild_tfree(e, q);
    at.offset -= 8 * static_cast<int64_t>(n);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(virbuild_laddr(e, &at)));
}

uint32_t virbuild_big_ult(CodegenContext *e, uint32_t a, uint32_t b)
{
    return virbuild_value_convert(
        e, virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32, 6, a, b, 0),
        vir::Type::I64);
}

uint32_t virbuild_big_k(CodegenContext *e, int64_t k)
{
    return virbuild_constant_integer(e, vir::Type::I64, k);
}

uint32_t virbuild_big_op(CodegenContext *e, vir::Op op, uint32_t a, uint32_t b)
{
    return virbuild_insn_append(e, op, vir::Type::I64, 0, a, b, 0);
}

uint32_t virbuild_big_cmp(CodegenContext *e, uint32_t cc, uint32_t a,
                          uint32_t b)
{
    return virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32, cc, a, b, 0);
}

uint32_t virbuild_big_select(CodegenContext *e, uint32_t cond, uint32_t a,
                             uint32_t b)
{
    return virbuild_insn_append(e, vir::Op::Select, vir::Type::I64, 0, cond, a,
                                b);
}

/* the address of the frame slot at offset, made in the current block */
uint32_t virbuild_big_slot_address(CodegenContext *e, int64_t offset)
{
    CodegenLvalue at = {
        .kind = CodegenLvalueFrame, .align = 8, .offset = offset};
    int r = virbuild_laddr(e, &at);
    uint32_t p = virbuild_register_read(e, r, vir::Type::Ptr);
    virbuild_tfree(e, r);
    return p;
}

uint32_t virbuild_big_load(CodegenContext *e, uint32_t base, unsigned i)
{
    uint32_t at =
        virbuild_insn_append(e, vir::Op::Ptradd, vir::Type::Ptr, 0, base,
                             virbuild_big_k(e, 8 * static_cast<int64_t>(i)), 0);
    return virbuild_insn_append(e, vir::Op::Load, vir::Type::I64,
                                virbuild_memory_flags_make(8, 8, false), at, 0,
                                0);
}

void virbuild_big_store(CodegenContext *e, uint32_t base, unsigned i,
                        uint32_t value)
{
    uint32_t at =
        virbuild_insn_append(e, vir::Op::Ptradd, vir::Type::Ptr, 0, base,
                             virbuild_big_k(e, 8 * static_cast<int64_t>(i)), 0);
    virbuild_insn_append(e, vir::Op::Store, vir::Type::Void,
                         virbuild_memory_flags_make(8, 8, false), at, value, 0);
}

/* w = (w ^ mask) - mask: w negated where mask is all ones */
void virbuild_big_negate_if(CodegenContext *e, uint32_t *w, unsigned n,
                            uint32_t mask)
{
    uint32_t carry =
        virbuild_big_op(e, vir::Op::And, mask, virbuild_big_k(e, 1));
    for (unsigned i = 0; i < n; i++) {
        uint32_t x = virbuild_big_op(e, vir::Op::Xor, w[i], mask);
        uint32_t s = virbuild_big_op(e, vir::Op::Add, x, carry);
        carry = virbuild_big_ult(e, s, carry);
        w[i] = s;
    }
}

/* out = x shifted by s bits (an i64; the width or more gives the fill):
   x's words between fill words in a frame slot, each result word from the
   two source words at a variable index */
void virbuild_big_shift(CodegenContext *e, const uint32_t *x, unsigned n,
                        uint32_t s, bool right, uint32_t fill, uint32_t *out)
{
    unsigned total = 3 * n + 2;
    int64_t slot = virbuild_walk_slot_temporary(e, 8 * total, 8);
    uint32_t base = virbuild_big_slot_address(e, slot);
    uint32_t zero = virbuild_big_k(e, 0);
    for (unsigned i = 0; i < total; i++) {
        uint32_t v = zero;
        if (i > n && i <= 2 * n)
            v = x[i - n - 1];
        else if (right && i > 2 * n)
            v = fill;
        virbuild_big_store(e, base, i, v);
    }
    uint32_t q = virbuild_big_op(e, vir::Op::Lshr, s, virbuild_big_k(e, 6));
    uint32_t nk = virbuild_big_k(e, n);
    q = virbuild_big_select(e, virbuild_big_cmp(e, 8, q, nk), nk, q);
    uint32_t b = virbuild_big_op(e, vir::Op::And, s, virbuild_big_k(e, 63));
    uint32_t nb = virbuild_big_op(e, vir::Op::Sub, virbuild_big_k(e, 63), b);
    uint32_t qb = virbuild_big_op(e, vir::Op::Shl, q, virbuild_big_k(e, 3));
    if (!right)
        qb = virbuild_big_op(e, vir::Op::Sub, zero, qb);
    uint32_t moved = virbuild_insn_append(e, vir::Op::Ptradd, vir::Type::Ptr, 0,
                                          base, qb, 0);
    uint32_t one = virbuild_big_k(e, 1);
    for (unsigned i = 0; i < n; i++) {
        uint32_t here = virbuild_big_load(e, moved, n + 1 + i);
        if (right) {
            uint32_t next = virbuild_big_load(e, moved, n + 2 + i);
            uint32_t lo = virbuild_big_op(e, vir::Op::Lshr, here, b);
            uint32_t hi = virbuild_big_op(
                e, vir::Op::Shl, virbuild_big_op(e, vir::Op::Shl, next, one),
                nb);
            out[i] = virbuild_big_op(e, vir::Op::Or, lo, hi);
        } else {
            uint32_t prev = virbuild_big_load(e, moved, n + i);
            uint32_t hi = virbuild_big_op(e, vir::Op::Shl, here, b);
            uint32_t lo = virbuild_big_op(
                e, vir::Op::Lshr, virbuild_big_op(e, vir::Op::Lshr, prev, one),
                nb);
            out[i] = virbuild_big_op(e, vir::Op::Or, lo, hi);
        }
    }
}

/* the low n words of x * y */
void virbuild_big_multiply(CodegenContext *e, const uint32_t *x,
                           const uint32_t *y, unsigned n, uint32_t *r)
{
    for (unsigned i = 0; i < n; i++)
        r[i] = virbuild_big_k(e, 0);
    for (unsigned i = 0; i < n; i++) {
        uint32_t carry = virbuild_big_k(e, 0);
        for (unsigned j = 0; i + j < n; j++) {
            uint32_t lo = virbuild_big_op(e, vir::Op::Mul, x[i], y[j]);
            uint32_t s1 = virbuild_big_op(e, vir::Op::Add, r[i + j], lo);
            uint32_t c1 = virbuild_big_ult(e, s1, lo);
            uint32_t s2 = virbuild_big_op(e, vir::Op::Add, s1, carry);
            uint32_t c2 = virbuild_big_ult(e, s2, carry);
            r[i + j] = s2;
            if (i + j + 1 < n) {
                uint32_t hi = virbuild_big_op(e, vir::Op::Umulhi, x[i], y[j]);
                carry =
                    virbuild_big_op(e, vir::Op::Add, hi,
                                    virbuild_big_op(e, vir::Op::Add, c1, c2));
            }
        }
    }
}

/* x / y (quotient) or x % y: the magnitudes divided a bit at a time in a
   loop over frame slots (the dividend shifted into the remainder), then
   the signs */
void virbuild_big_divide(CodegenContext *e, uint32_t *x, uint32_t *y,
                         unsigned n, bool sgn, bool quotient, uint32_t *r)
{
    uint32_t sx = virbuild_big_k(e, 0), sy = sx;
    if (sgn) {
        uint32_t k63 = virbuild_big_k(e, 63);
        sx = virbuild_big_op(e, vir::Op::Ashr, x[n - 1], k63);
        sy = virbuild_big_op(e, vir::Op::Ashr, y[n - 1], k63);
        virbuild_big_negate_if(e, x, n, sx);
        virbuild_big_negate_if(e, y, n, sy);
    }
    uint32_t mask = sx;
    if (quotient)
        mask = virbuild_big_op(e, vir::Op::Xor, sx, sy);
    /* N (dividend, then quotient), R (remainder), D (divisor), the count,
       the sign mask */
    int64_t slot = virbuild_walk_slot_temporary(e, 8 * (3 * n + 2), 8);
    uint32_t base = virbuild_big_slot_address(e, slot);
    for (unsigned i = 0; i < n; i++) {
        virbuild_big_store(e, base, i, x[i]);
        virbuild_big_store(e, base, n + i, virbuild_big_k(e, 0));
        virbuild_big_store(e, base, 2 * n + i, y[i]);
    }
    virbuild_big_store(e, base, 3 * n, virbuild_big_k(e, 64 * n));
    virbuild_big_store(e, base, 3 * n + 1, mask);
    uint32_t loop = virbuild_walk_label_new(e);
    virbuild_label(e, loop);
    base = virbuild_big_slot_address(e, slot);
    uint32_t w[2 * VIRBUILD_BIG_WORDS_MAX], d[VIRBUILD_BIG_WORDS_MAX];
    for (unsigned i = 0; i < 2 * n; i++)
        w[i] = virbuild_big_load(e, base, i);
    for (unsigned i = 0; i < n; i++)
        d[i] = virbuild_big_load(e, base, 2 * n + i);
    /* (R:N) <<= 1 */
    uint32_t one = virbuild_big_k(e, 1), k63 = virbuild_big_k(e, 63);
    for (unsigned i = 2 * n; i-- > 0;) {
        uint32_t v = virbuild_big_op(e, vir::Op::Shl, w[i], one);
        if (i)
            v = virbuild_big_op(
                e, vir::Op::Or, v,
                virbuild_big_op(e, vir::Op::Lshr, w[i - 1], k63));
        w[i] = v;
    }
    /* R >= D: from the low word up, a word that differs decides */
    uint32_t ge = virbuild_big_cmp(e, 9, w[n], d[0]);
    for (unsigned i = 1; i < n; i++)
        ge = virbuild_insn_append(e, vir::Op::Select, vir::Type::I32, 0,
                                  virbuild_big_cmp(e, 0, w[n + i], d[i]), ge,
                                  virbuild_big_cmp(e, 9, w[n + i], d[i]));
    uint32_t borrow = virbuild_big_k(e, 0);
    for (unsigned i = 0; i < n; i++) {
        uint32_t a = w[n + i];
        uint32_t t = virbuild_big_op(e, vir::Op::Sub, a, d[i]);
        uint32_t b1 = virbuild_big_ult(e, a, d[i]);
        uint32_t b2 = virbuild_big_ult(e, t, borrow);
        t = virbuild_big_op(e, vir::Op::Sub, t, borrow);
        borrow = virbuild_big_op(e, vir::Op::Or, b1, b2);
        w[n + i] = virbuild_big_select(e, ge, t, a);
    }
    w[0] = virbuild_big_op(e, vir::Op::Or, w[0],
                           virbuild_value_convert(e, ge, vir::Type::I64));
    for (unsigned i = 0; i < 2 * n; i++)
        virbuild_big_store(e, base, i, w[i]);
    uint32_t count = virbuild_big_op(e, vir::Op::Sub,
                                     virbuild_big_load(e, base, 3 * n), one);
    virbuild_big_store(e, base, 3 * n, count);
    virbuild_branch_if(e, virbuild_big_cmp(e, 1, count, virbuild_big_k(e, 0)),
                       loop, true);
    base = virbuild_big_slot_address(e, slot);
    unsigned from = n;
    if (quotient)
        from = 0;
    for (unsigned i = 0; i < n; i++)
        r[i] = virbuild_big_load(e, base, from + i);
    if (sgn)
        virbuild_big_negate_if(e, r, n, virbuild_big_load(e, base, 3 * n + 1));
}

/* the count of a big shift, as an i64 */
uint32_t virbuild_big_count(CodegenContext *e, CodegenValue b)
{
    int q = virbuild_toreg(e, &b);
    uint32_t s = virbuild_register_read(e, q, vir::Type::I64);
    virbuild_tfree(e, q);
    return s;
}
} // namespace

VPRIV CodegenValue virbuild_bigconst(CodegenContext *e, cc::AstQualifiedType t,
                                     const uint32_t *words, I128 small)
{
    unsigned n = virbuild_big_word_count(e, t);
    uint32_t w[VIRBUILD_BIG_WORDS_MAX];
    for (unsigned i = 0; i < n; i++) {
        uint64_t word;
        if (words)
            word = static_cast<uint64_t>(words[2 * i]) |
                   static_cast<uint64_t>(words[2 * i + 1]) << 32;
        else if (i < 2)
            word = static_cast<uint64_t>(static_cast<U128>(small) >> (i * 64));
        else if (small < 0)
            word = UINT64_MAX;
        else
            word = 0;
        w[i] = virbuild_constant_integer(e, vir::Type::I64,
                                         static_cast<int64_t>(word));
    }
    return virbuild_big_pack(e, t, w);
}
VPRIV CodegenValue virbuild_bigbin(CodegenContext *e, int op,
                                   cc::AstQualifiedType t, CodegenValue a,
                                   CodegenValue b)
{
    vir::Op opcode;
    switch (op) {
    case lex::LexTokenPlus:
        opcode = vir::Op::Add;
        break;
    case lex::LexTokenMinus:
        opcode = vir::Op::Sub;
        break;
    case lex::LexTokenAmpersand:
        opcode = vir::Op::And;
        break;
    case lex::LexTokenPipe:
        opcode = vir::Op::Or;
        break;
    case lex::LexTokenCaret:
        opcode = vir::Op::Xor;
        break;
    default:
        opcode = vir::Op::Nop;
        break;
    }
    unsigned n = virbuild_big_word_count(e, t);
    uint32_t x[VIRBUILD_BIG_WORDS_MAX], y[VIRBUILD_BIG_WORDS_MAX],
        r[VIRBUILD_BIG_WORDS_MAX];
    virbuild_big_words(e, a, n, x);
    bool sgn = virbuild_walk_type_is_signed(e->compile_context, t);
    if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) {
        bool right = op == lex::LexTokenGreaterGreater;
        uint32_t fill = virbuild_big_k(e, 0);
        if (right && sgn)
            fill = virbuild_big_op(e, vir::Op::Ashr, x[n - 1],
                                   virbuild_big_k(e, 63));
        virbuild_big_shift(e, x, n, virbuild_big_count(e, b), right, fill, r);
        return virbuild_big_pack(e, t, r);
    }
    virbuild_big_words(e, b, n, y);
    switch (op) {
    case lex::LexTokenStar:
        virbuild_big_multiply(e, x, y, n, r);
        return virbuild_big_pack(e, t, r);
    case lex::LexTokenSlash:
    case lex::LexTokenPercent:
        virbuild_big_divide(e, x, y, n, sgn, op == lex::LexTokenSlash, r);
        return virbuild_big_pack(e, t, r);
    default:
        break;
    }
    if (opcode == vir::Op::Nop)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_precise_integer));
    uint32_t carry = virbuild_constant_integer(e, vir::Type::I64, 0);
    for (unsigned i = 0; i < n; i++) {
        uint32_t d =
            virbuild_insn_append(e, opcode, vir::Type::I64, 0, x[i], y[i], 0);
        if (opcode == vir::Op::Add) {
            /* (the carry out: past either addition) */
            uint32_t c1 = virbuild_big_ult(e, d, x[i]);
            uint32_t d2 = virbuild_insn_append(e, vir::Op::Add, vir::Type::I64,
                                               0, d, carry, 0);
            uint32_t c2 = virbuild_big_ult(e, d2, d);
            carry = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, c1,
                                         c2, 0);
            d = d2;
        } else if (opcode == vir::Op::Sub) {
            uint32_t b1 = virbuild_big_ult(e, x[i], y[i]);
            uint32_t b2 = virbuild_big_ult(e, d, carry);
            uint32_t d2 = virbuild_insn_append(e, vir::Op::Sub, vir::Type::I64,
                                               0, d, carry, 0);
            carry = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, b1,
                                         b2, 0);
            d = d2;
        }
        r[i] = d;
    }
    return virbuild_big_pack(e, t, r);
}
VPRIV CodegenValue virbuild_bigcmp(CodegenContext *e, int op,
                                   cc::AstQualifiedType t, CodegenValue a,
                                   CodegenValue b)
{
    unsigned n = virbuild_big_word_count(e, t);
    bool sgn = virbuild_walk_type_is_signed(e->compile_context, t);
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> x;
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> y;
    /* (the result's register taken before the operands free theirs: a
       switch keeps its operand's, op_tkeep, as virbuild_wcmp) */
    int q = virbuild_treg(e);
    virbuild_big_words(e, a, n, x.data());
    virbuild_big_words(e, b, n, y.data());
    /* from the low word up: a word that differs decides, its sign the top one's */
    uint32_t result = virbuild_insn_append(
        e, vir::Op::Icmp, vir::Type::I32,
        virbuild_integer_condition_code(op, sgn && n == 1), x[0], y[0], 0);
    for (unsigned i = 1; i < n; i++) {
        uint32_t eq = virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32, 0,
                                           x[i], y[i], 0);
        uint32_t here = virbuild_insn_append(
            e, vir::Op::Icmp, vir::Type::I32,
            virbuild_integer_condition_code(op, sgn && i == n - 1), x[i], y[i],
            0);
        result = virbuild_insn_append(e, vir::Op::Select, vir::Type::I32, 0, eq,
                                      result, here);
    }
    virbuild_register_write(e, q, result);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(q));
}
/* the VIR operation and vector type of a lane-wise binary operator on two
   vectors of type vt, where VIR has both (4 lanes of int or float, 2 of long
   long or double) */
static bool virbuild_vector_op(CodegenContext *e, int op,
                               cc::AstQualifiedType vt, vir::Op *vir_op,
                               vir::Type *type, int *lane)
{
    cc::Context *c = e->compile_context;
    cc::AstQualifiedType element = T(c, vt)->base;
    bool real = codegen_type_is_float(c, element);
    uint64_t size = codegen_type_size(c, element);

    if (size != 4 && size != 8)
        return false;
    *type = virbuild_vector_type(e, vt, lane);
    switch (op) {
    case lex::LexTokenPlus:
        *vir_op = vir::Op::Add;
        if (real)
            *vir_op = vir::Op::Fadd;
        return true;
    case lex::LexTokenMinus:
        *vir_op = vir::Op::Sub;
        if (real)
            *vir_op = vir::Op::Fsub;
        return true;
    case lex::LexTokenStar:
        *vir_op = vir::Op::Mul;
        if (real)
            *vir_op = vir::Op::Fmul;
        return real || *lane == 4; /* (no 64-bit lane multiply) */
    case lex::LexTokenSlash:
        *vir_op = vir::Op::Fdiv;
        return real;
    case lex::LexTokenAmpersand:
        *vir_op = vir::Op::And;
        return !real;
    case lex::LexTokenPipe:
        *vir_op = vir::Op::Or;
        return !real;
    case lex::LexTokenCaret:
        *vir_op = vir::Op::Xor;
        return !real;
    default:
        return false;
    }
}

/* a scalar (the value in register rs, `size` bytes) repeated through 64 bits,
   for a splat of every lane; a float constant is made at compile time */
static uint32_t virbuild_splat_pattern(CodegenContext *e, int rs, unsigned size)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t *held = virbuild_variable_slot(e, V->current_block,
                                            static_cast<uint32_t>(rs), false);
    const vir::Insn *in = nullptr;

    if (held)
        in = &V->insns[*held].insn;
    if (in && (in->op == vir::Op::Fconst || in->op == vir::Op::Iconst)) {
        uint64_t bits = in->b | static_cast<uint64_t>(in->c) << 32;

        if (size == 4)
            bits = (bits & 0xffffffff) * 0x100000001ull;
        else if (size == 2)
            bits = (bits & 0xffff) * 0x0001000100010001ull;
        else if (size == 1)
            bits = (bits & 0xff) * 0x0101010101010101ull;
        return virbuild_constant_integer(e, vir::Type::I64,
                                         static_cast<int64_t>(bits));
    }
    uint32_t s = virbuild_register_read(e, rs, vir::Type::I64);
    if (size < 8) {
        int64_t mask = 0xff, every = 0x0101010101010101;

        if (size == 2) {
            mask = 0xffff;
            every = 0x0001000100010001;
        } else if (size == 4) {
            mask = 0xffffffff;
            every = 0x0000000100000001;
        }
        s = virbuild_insn_append(
            e, vir::Op::And, vir::Type::I64, 0, s,
            virbuild_constant_integer(e, vir::Type::I64, mask), 0);
        s = virbuild_insn_append(
            e, vir::Op::Mul, vir::Type::I64, 0, s,
            virbuild_constant_integer(e, vir::Type::I64, every), 0);
    }
    return s;
}

static uint32_t virbuild_vector_splat64(CodegenContext *e, int rs,
                                        unsigned size)
{
    return virbuild_insn_append(e, vir::Op::Vsplat, vir::Type::I64x2, 0,
                                virbuild_splat_pattern(e, rs, size), 0, 0);
}

static uint32_t virbuild_vector_constant64(CodegenContext *e, int64_t k)
{
    return virbuild_insn_append(e, vir::Op::Vsplat, vir::Type::I64x2, 0,
                                virbuild_constant_integer(e, vir::Type::I64, k),
                                0, 0);
}

/* whether register r holds an integer constant here: its value */
static bool virbuild_register_constant(CodegenContext *e, int r, int64_t *out)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t *held = virbuild_variable_slot(e, V->current_block,
                                            static_cast<uint32_t>(r), false);

    if (!held || V->insns[*held].insn.op != vir::Op::Iconst)
        return false;
    *out = static_cast<int64_t>(V->insns[*held].insn.b |
                                static_cast<uint64_t>(V->insns[*held].insn.c)
                                    << 32);
    return true;
}

/* an unsigned lane divided by a power of two is a shift right: the divisor's
   shift count, or -1 */
static int virbuild_divide_shift(CodegenContext *e, int op,
                                 cc::AstQualifiedType vt, bool a_vector,
                                 bool b_vector, int rb)
{
    cc::Context *c = e->compile_context;
    cc::AstQualifiedType element = T(c, vt)->base;
    int64_t divisor;

    if (op != lex::LexTokenSlash || !a_vector || b_vector ||
        codegen_type_is_float(c, element) ||
        virbuild_walk_type_is_signed(c, element) ||
        !virbuild_register_constant(e, rb, &divisor) || divisor <= 0 ||
        (divisor & (divisor - 1)))
        return -1;
    int shift = 0;

    while ((int64_t{1} << shift) != divisor)
        shift++;
    return shift;
}

/* an integer operation the direct emitter does with a few SSE2 instructions
   (x64_vector_plan_get): unsigned order by flipping the signs, "not" by an
   exclusive or, a 32-bit product through pmuludq on the even and the odd
   lanes; everything as i64x2 bits */
static bool virbuild_vector_planned(CodegenContext *e, int op,
                                    cc::AstQualifiedType vt, bool a_vector,
                                    bool b_vector, int ra, int rb,
                                    const CodegenLvalue *to, bool unary, int at)
{
    cc::Context *c = e->compile_context;
    X64VectorPlan p;
    const vir::Type T2 = vir::Type::I64x2;
    auto size = static_cast<unsigned>(codegen_type_size(c, T(c, vt)->base));

    if (!x64_vector_plan_get(e, op, vt, a_vector, b_vector, unary, &p))
        return false;
    auto operand = [&](bool vector, int r) {
        if (vector)
            return virbuild_vector_load(e, T2, 8, r, at);
        return virbuild_vector_splat64(e, r, size);
    };
    auto x86 = [&](uint32_t code, uint32_t x, uint32_t y) {
        return virbuild_insn_append(e, vir::Op::X86, T2, 0, x, y, code);
    };
    uint32_t x, y;

    if (unary) {
        /* -a is 0 - a, ~a is a xor all ones */
        y = operand(true, ra);
        x = virbuild_vector_constant64(e, 0);
        if (op == lex::LexTokenTilde) {
            x = x86(x64_x86_operator_code("pcmpeqd"), x, x);
            x = virbuild_insn_append(e, vir::Op::Xor, T2, 0, x, y, 0);
        } else {
            x = x86(p.code, x, y);
        }
        virbuild_vector_store(e, x, T2, to);
        return true;
    }
    x = operand(a_vector, ra);
    y = operand(b_vector, rb);
    if (p.bias) {
        auto sign = static_cast<int64_t>(0x8080808080808080);

        if (size == 2)
            sign = static_cast<int64_t>(0x8000800080008000);
        else if (size == 4)
            sign = static_cast<int64_t>(0x8000000080000000);
        uint32_t flip = virbuild_vector_constant64(e, sign);
        x = virbuild_insn_append(e, vir::Op::Xor, T2, 0, x, flip, 0);
        y = virbuild_insn_append(e, vir::Op::Xor, T2, 0, y, flip, 0);
    }
    if (p.swap) {
        uint32_t s = x;
        x = y;
        y = s;
    }
    if (p.dwords) {
        /* lanes 0 and 2 by pmuludq; lanes 1 and 3 by the same on the values
           shifted down, shifted back up and put beside them */
        uint32_t count = virbuild_insn_append(
            e, vir::Op::Vinsert, vir::Type::I32x4, 0,
            virbuild_insn_append(
                e, vir::Op::Vsplat, vir::Type::I32x4, 0,
                virbuild_constant_integer(e, vir::Type::I32, 0), 0, 0),
            virbuild_constant_integer(e, vir::Type::I32, 32), 0);
        uint32_t even = x86(p.code, x, y);
        uint32_t high_x = x86(x64_x86_operator_code("psrlq"), x, count);
        uint32_t high_y = x86(x64_x86_operator_code("psrlq"), y, count);
        uint32_t odd = x86(x64_x86_operator_code("psllq"),
                           x86(p.code, high_x, high_y), count);
        uint32_t low =
            virbuild_insn_append(e, vir::Op::And, T2, 0, even,
                                 virbuild_vector_constant64(e, 0xffffffff), 0);
        x = virbuild_insn_append(e, vir::Op::Or, T2, 0, low, odd, 0);
    } else {
        x = x86(p.code, x, y);
    }
    if (p.invert) {
        uint32_t ones = x86(x64_x86_operator_code("pcmpeqd"), x, x);
        x = virbuild_insn_append(e, vir::Op::Xor, T2, 0, x, ones, 0);
    }
    virbuild_vector_store(e, x, T2, to);
    return true;
}

/* one 16-byte vector operation, `at` bytes into the operands (a 16-byte
   operation, or a half of a 32-byte one); false: no instruction for it */
static bool virbuild_vector_lanes(CodegenContext *e, int op,
                                  cc::AstQualifiedType vt, bool a_vector,
                                  bool b_vector, int ra, int rb,
                                  const CodegenLvalue *d, bool unary, int at)
{
    CodegenLvalue to = *d;
    to.offset += at;
    vir::Op vir_op = vir::Op::Nop;
    vir::Type type = vir::Type::Void;
    int lane = 0;
    if (!unary && a_vector && b_vector &&
        virbuild_vector_op(e, op, vt, &vir_op, &type, &lane)) {
        virbuild_vector_binary(e, vir_op, 0, type, lane, ra, rb, &to, at);
        return true;
    }
    uint32_t code = 0;
    bool swapped = false;
    auto size = static_cast<unsigned>(
        codegen_type_size(e->compile_context, T(e->compile_context, vt)->base));
    if (unary && op == lex::LexTokenTilde &&
        !codegen_type_is_float(e->compile_context,
                               T(e->compile_context, vt)->base)) {
        /* ~a: a xor all ones, which a compared with itself gives */
        uint32_t x = virbuild_vector_load(e, vir::Type::I64x2, 8, ra, at);
        uint32_t ones =
            virbuild_insn_append(e, vir::Op::X86, vir::Type::I64x2, 0, x, x,
                                 x64_x86_operator_code("pcmpeqd"));
        uint32_t not_x = virbuild_insn_append(e, vir::Op::Xor, vir::Type::I64x2,
                                              0, x, ones, 0);
        virbuild_vector_store(e, not_x, vir::Type::I64x2, &to);
        return true;
    }
    if (!unary && a_vector && !b_vector &&
        (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater)) {
        /* a shift: the count in an xmm register */
        if (x64_x86_shift_code(e, op, vt, 0, &code)) {
            code &= 0xfff;
            type = virbuild_vector_type(e, vt, &lane);
            virbuild_vector_scalar(e, vir::Op::X86, code, type, lane, ra, rb,
                                   size, false, &to, at);
            return true;
        }
    }
    if (!unary && a_vector && !b_vector &&
        !codegen_type_is_float(e->compile_context,
                               T(e->compile_context, vt)->base) &&
        x64_x86_operation_code(e, op, vt, &code, &swapped) && !swapped) {
        /* a vector and a scalar: the scalar in every lane */
        type = virbuild_vector_type(e, vt, &lane);
        virbuild_vector_scalar(e, vir::Op::X86, code, type, lane, ra, rb, size,
                               true, &to, at);
        return true;
    }
    if (!unary && a_vector && b_vector &&
        x64_x86_operation_code(e, op, vt, &code, &swapped)) {
        int first = ra, second = rb;
        if (swapped) {
            first = rb;
            second = ra;
        }
        type = virbuild_vector_type(e, vt, &lane);
        virbuild_vector_binary(e, vir::Op::X86, code, type, lane, first, second,
                               &to, at);
        return true;
    }
    int divide_shift = virbuild_divide_shift(e, op, vt, a_vector, b_vector, rb);

    if (divide_shift >= 0 &&
        x64_x86_shift_code(e, lex::LexTokenGreaterGreater, vt, 0, &code)) {
        type = virbuild_vector_type(e, vt, &lane);
        uint32_t count = virbuild_insn_append(
            e, vir::Op::Vinsert, vir::Type::I32x4, 0,
            virbuild_insn_append(
                e, vir::Op::Vsplat, vir::Type::I32x4, 0,
                virbuild_constant_integer(e, vir::Type::I32, 0), 0, 0),
            virbuild_constant_integer(e, vir::Type::I32, divide_shift), 0);

        virbuild_vector_store(
            e,
            virbuild_insn_append(e, vir::Op::X86, type, 0,
                                 virbuild_vector_load(e, type, lane, ra, at),
                                 count, code & 0xfff),
            type, &to);
        return true;
    }
    if (unary && op == lex::LexTokenMinus &&
        codegen_type_is_float(e->compile_context,
                              T(e->compile_context, vt)->base)) {
        /* -a: the sign bit flipped */
        auto sign_bits = static_cast<int64_t>(0x8000000000000000);

        if (size == 4)
            sign_bits = static_cast<int64_t>(0x8000000080000000);
        uint32_t sign = virbuild_vector_constant64(e, sign_bits);

        virbuild_vector_store(
            e,
            virbuild_insn_append(
                e, vir::Op::Xor, vir::Type::I64x2, 0,
                virbuild_vector_load(e, vir::Type::I64x2, 8, ra, at), sign, 0),
            vir::Type::I64x2, &to);
        return true;
    }
    if (!unary && a_vector != b_vector &&
        codegen_type_is_float(e->compile_context,
                              T(e->compile_context, vt)->base) &&
        x64_x86_operation_code(e, op, vt, &code, &swapped)) {
        /* a float vector and a scalar: the scalar's bits in every lane */
        type = virbuild_vector_type(e, vt, &lane);
        uint32_t x, y, splat;
        int scalar = ra;

        if (a_vector)
            scalar = rb;
        splat = virbuild_vector_splat64(e, scalar, size);
        x = splat;
        y = splat;
        if (a_vector)
            x = virbuild_vector_load(e, type, lane, ra, at);
        else
            y = virbuild_vector_load(e, type, lane, rb, at);
        if (swapped) {
            uint32_t t = x;

            x = y;
            y = t;
        }
        virbuild_vector_store(
            e, virbuild_insn_append(e, vir::Op::X86, type, 0, x, y, code), type,
            &to);
        return true;
    }
    return virbuild_vector_planned(e, op, vt, a_vector, b_vector, ra, rb, &to,
                                   unary, at);
}

/* __builtin_convertvector between signed dwords and floats: one instruction
   on the whole vector (16 bytes; 32 and 64 where the function may hold them) */
VPRIV bool virbuild_vector_convert(CodegenContext *e, int ra,
                                   cc::AstQualifiedType from,
                                   cc::AstQualifiedType to,
                                   const CodegenLvalue *d)
{
    cc::Context *c = e->compile_context;

    if (!CODEGEN_IS_X64(c) || x64_target_has_no_simd(e) ||
        codegen_type_is_bool_vector(c, from) ||
        codegen_type_is_bool_vector(c, to))
        return false;
    cc::AstQualifiedType fe = T(c, from)->base, te = T(c, to)->base;
    uint64_t bytes = codegen_type_size(c, from);

    if (codegen_type_is_float(c, fe) && codegen_type_is_float(c, te) &&
        KIND(c, fe) != cc::AstTypeBfloat16 &&
        KIND(c, te) != cc::AstTypeBfloat16 &&
        ((codegen_type_size(c, fe) == 2 && codegen_type_size(c, te) == 4) ||
         (codegen_type_size(c, fe) == 4 && codegen_type_size(c, te) == 2))) {
        /* half floats: vcvtph2ps and vcvtps2ph (round to nearest), 8 or 16
           lanes (F16C; the 16-lane one on zmm) */
        bool widen = codegen_type_size(c, fe) == 2;
        uint64_t half_bytes = codegen_type_size(c, fe), lanes;

        if (widen)
            lanes = bytes / half_bytes;
        else
            lanes = bytes / 4;
        if (lanes != 8 && lanes != 16)
            return false;
        if (!x86_feature_has(
                cc::x86_features_get(c, e->walk_state->function_symbol),
                X86_FEATURE_F16C))
            return false;
        vir::Type narrow_type = virbuild_wide_type(e, lanes * 2),
                  float_type = virbuild_wide_type(e, lanes * 4);

        if (lanes == 8)
            narrow_type = vir::Type::I64x2;
        if (narrow_type == vir::Type::Void || float_type == vir::Type::Void)
            return false;
        uint32_t held, converted;

        if (widen) {
            held = virbuild_vector_load(e, narrow_type, 8, ra, 0);
            converted = virbuild_insn_append(
                e, vir::Op::X86, float_type, 0, held, held,
                x64_x86_operator_code("cvtph2ps") | X64X86Unary);
            virbuild_vector_store(e, converted, float_type, d);
        } else {
            held = virbuild_vector_load(e, float_type, 8, ra, 0);
            converted = virbuild_insn_append(e, vir::Op::X86, narrow_type, 0,
                                             held, held,
                                             x64_x86_operator_code("cvtps2ph") |
                                                 X64X86Unary | X64X86Immediate);
            virbuild_vector_store(e, converted, narrow_type, d);
        }
        return true;
    }

    if (!codegen_type_is_float(c, fe) && codegen_type_is_float(c, te) &&
        codegen_type_size(c, fe) == 8 &&
        (codegen_type_size(c, te) == 4 || codegen_type_size(c, te) == 8) &&
        bytes >= 64 && bytes % 64 == 0 &&
        virbuild_wide_type(e, 64) != vir::Type::Void &&
        x86_feature_has(cc::x86_features_get(c, e->walk_state->function_symbol),
                        X86_FEATURE_AVX512DQ)) {
        /* quadwords to floats or doubles: AVX512DQ's vcvt[u]qq2ps and pd, 8
           lanes at a time */
        bool to_float = codegen_type_size(c, te) == 4,
             sign = virbuild_walk_type_is_signed(c, fe);
        const char *mnemonic;

        if (to_float && sign)
            mnemonic = "cvtqq2ps";
        else if (to_float)
            mnemonic = "cvtuqq2ps";
        else if (sign)
            mnemonic = "cvtqq2pd";
        else
            mnemonic = "cvtuqq2pd";
        vir::Type source_type = virbuild_wide_type(e, 64);
        vir::Type result_type = source_type;

        if (to_float)
            result_type = virbuild_wide_type(e, 32);
        if (result_type == vir::Type::Void)
            return false;
        for (uint64_t at = 0; at < bytes; at += 64) {
            CodegenLvalue part = *d;

            auto result_at = static_cast<int64_t>(at);

            if (to_float)
                result_at = static_cast<int64_t>(at / 2);
            part.offset += result_at;
            uint32_t held = virbuild_vector_load(e, source_type, 8, ra,
                                                 static_cast<int>(at));

            virbuild_vector_store(
                e,
                virbuild_insn_append(
                    e, vir::Op::X86, result_type, 0, held, held,
                    x64_x86_operator_code(mnemonic) | X64X86Unary),
                result_type, &part);
        }
        return true;
    }
    if (!codegen_type_is_float(c, fe) && !codegen_type_is_float(c, te) &&
        codegen_type_size(c, fe) > codegen_type_size(c, te) && bytes >= 64 &&
        bytes % 64 == 0 && virbuild_wide_type(e, 64) != vir::Type::Void &&
        codegen_type_size(c, to) * codegen_type_size(c, fe) ==
            bytes * codegen_type_size(c, te)) {
        /* integers to narrower ones: vpmov[qd,qw,dw,db,wb], 64 source bytes
           at a time */
        uint64_t from_size = codegen_type_size(c, fe),
                 to_size = codegen_type_size(c, te);
        const char *mnemonic = nullptr;

        if (from_size == 8 && to_size == 4)
            mnemonic = "pmovqd";
        else if (from_size == 8 && to_size == 2)
            mnemonic = "pmovqw";
        else if (from_size == 4 && to_size == 2)
            mnemonic = "pmovdw";
        else if (from_size == 4 && to_size == 1)
            mnemonic = "pmovdb";
        else if (from_size == 2 && to_size == 1)
            mnemonic = "pmovwb";
        if (!mnemonic)
            return false;
        uint64_t result_bytes = 64 * to_size / from_size;
        vir::Type source_type = virbuild_wide_type(e, 64), result_type;

        if (result_bytes == 32)
            result_type = virbuild_wide_type(e, 32);
        else
            result_type = vir::Type::I64x2;
        if (result_type == vir::Type::Void)
            return false;
        uint32_t code = x64_x86_operator_code(mnemonic) | X64X86Unary;

        for (uint64_t at = 0; at < bytes; at += 64) {
            CodegenLvalue part = *d;

            part.offset += static_cast<int64_t>(at / from_size * to_size);
            uint32_t held = virbuild_vector_load(e, source_type, 8, ra,
                                                 static_cast<int>(at));

            virbuild_vector_store(e,
                                  virbuild_insn_append(e, vir::Op::X86,
                                                       result_type, 0, held,
                                                       held, code),
                                  result_type, &part);
        }
        return true;
    }
    if (!codegen_type_is_float(c, fe) && !codegen_type_is_float(c, te) &&
        codegen_type_size(c, fe) == 4 && codegen_type_size(c, te) == 8 &&
        codegen_type_size(c, to) == 2 * bytes && bytes >= 16) {
        /* dwords to qwords: vpmovzxdq or vpmovsxdq, a ymm or zmm of qwords
           from each half-register of dwords */
        unsigned source_bytes = 16;
        vir::Type result_type = virbuild_wide_type(e, 32);

        if (virbuild_wide_type(e, 64) != vir::Type::Void && bytes % 32 == 0) {
            source_bytes = 32;
            result_type = virbuild_wide_type(e, 64);
        }
        if (result_type == vir::Type::Void || bytes % source_bytes)
            return false;
        vir::Type source_type = vir::Type::I64x2;

        if (source_bytes == 32)
            source_type = virbuild_wide_type(e, 32);
        const char *extend = "pmovzxdq";

        if (virbuild_walk_type_is_signed(c, fe))
            extend = "pmovsxdq";
        uint32_t code = x64_x86_operator_code(extend) | X64X86Unary;

        for (uint64_t at = 0; at < bytes; at += source_bytes) {
            CodegenLvalue part = *d;

            part.offset += static_cast<int64_t>(at * 2);
            uint32_t held = virbuild_vector_load(e, source_type, 8, ra,
                                                 static_cast<int>(at));

            virbuild_vector_store(e,
                                  virbuild_insn_append(e, vir::Op::X86,
                                                       result_type, 0, held,
                                                       held, code),
                                  result_type, &part);
        }
        return true;
    }
    if (codegen_type_size(c, fe) != 4 || codegen_type_size(c, te) != 4 ||
        codegen_type_size(c, to) != bytes ||
        codegen_type_is_float(c, fe) == codegen_type_is_float(c, te))
        return false;
    cc::AstQualifiedType integer = fe;

    if (codegen_type_is_float(c, fe))
        integer = te;
    if (!virbuild_walk_type_is_signed(c, integer))
        return false;
    vir::Type type = vir::Type::I64x2;

    if (bytes == 32 || bytes == 64)
        type = virbuild_wide_type(e, bytes);
    else if (bytes != 16)
        return false;
    if (type == vir::Type::Void)
        return false;
    const char *mnemonic = "cvtdq2ps";

    if (codegen_type_is_float(c, fe))
        mnemonic = "cvttps2dq";
    uint32_t code = x64_x86_operator_code(mnemonic);

    if (type == vir::Type::I64x8 && !x64_x86_code_exists_on_zmm(code))
        return false;
    virbuild_vector_binary(e, vir::Op::X86, code | X64X86Unary, type, 8, ra, -1,
                           d, 0);
    return true;
}

/* x86-64: the operations above in VIR, a 32-byte one as its two halves (SSE
   instructions: what AVX2 does to each); a function with another 16-byte one
   goes to the direct emitter, and another 32-byte one is done lane by lane */
/* one part of a vector operation: `bytes` (16, or a register's width) of the
   operands, `at` bytes in */
static bool virbuild_vector_operation_part(CodegenContext *e, int op,
                                           cc::AstQualifiedType vt,
                                           unsigned bytes, int at,
                                           bool a_vector, bool b_vector, int ra,
                                           int rb, const CodegenLvalue *whole,
                                           bool unary)
{
    CodegenLvalue part_lvalue = *whole;
    part_lvalue.offset += at;
    const CodegenLvalue *d = &part_lvalue;
    cc::Context *c = e->compile_context;
    if (!CODEGEN_IS_X64(c))
        return false;
    vir::Type wide = virbuild_wide_type(e, bytes);

    /* (a floating comparison goes by halves: its one-instruction form on the
       whole vector compares with the wrong predicate) */
    bool floating_compare =
        codegen_type_is_float(c, T(c, vt)->base) &&
        (op == lex::LexTokenEqualEqual || op == lex::LexTokenExclamationEqual ||
         op == lex::LexTokenLess || op == lex::LexTokenLessEqual ||
         op == lex::LexTokenGreater || op == lex::LexTokenGreaterEqual);

    if (wide != vir::Type::Void && unary && op == lex::LexTokenTilde &&
        !codegen_type_is_float(c, T(c, vt)->base)) {
        uint32_t x = virbuild_vector_load(e, wide, 8, ra, at);
        uint32_t ones = virbuild_insn_append(
            e, vir::Op::Vsplat, wide, 0,
            virbuild_constant_integer(e, vir::Type::I64, -1), 0, 0);
        uint32_t not_x = virbuild_insn_append(e, vir::Op::X86, wide, 0, x, ones,
                                              x64_x86_operator_code("pxor"));
        CodegenLvalue to = *whole;
        to.offset += at;
        virbuild_vector_store(e, not_x, wide, &to);
        return true;
    }
    if (wide != vir::Type::Void && !unary && a_vector && b_vector &&
        !floating_compare) {
        uint32_t code = 0;
        bool swapped = false;

        if (x64_x86_operation_code(e, op, vt, &code, &swapped) &&
            (wide == vir::Type::I64x4 || x64_x86_code_exists_on_zmm(code))) {
            /* one VEX or EVEX instruction on the whole vectors */
            int first = ra, second = rb;

            if (swapped) {
                first = rb;
                second = ra;
            }
            virbuild_vector_binary(e, vir::Op::X86, code, wide, 8, first,
                                   second, d, at);
            return true;
        }
    }
    if (wide != vir::Type::Void && !unary && floating_compare) {
        /* a wide float compare: vcmpps or vcmppd with the predicate (the
           lanes of the result all ones or zero; zmm through a mask) */
        int predicate = 0;
        bool swap =
            op == lex::LexTokenGreater || op == lex::LexTokenGreaterEqual;

        if (op == lex::LexTokenExclamationEqual)
            predicate = 4;
        else if (op == lex::LexTokenLess || op == lex::LexTokenGreater)
            predicate = 1;
        else if (op == lex::LexTokenLessEqual ||
                 op == lex::LexTokenGreaterEqual)
            predicate = 2;
        auto size = static_cast<unsigned>(codegen_type_size(c, T(c, vt)->base));
        const char *mnemonic = "cmpps";

        if (size == 8)
            mnemonic = "cmppd";
        uint32_t code = x64_x86_operator_code(mnemonic) | X64X86Immediate |
                        static_cast<uint32_t>(predicate) << 16;
        uint32_t x, y;

        if (a_vector)
            x = virbuild_vector_load(e, wide, 8, ra, at);
        else
            x = virbuild_insn_append(e, vir::Op::Vsplat, wide, 0,
                                     virbuild_splat_pattern(e, ra, size), 0, 0);
        if (b_vector)
            y = virbuild_vector_load(e, wide, 8, rb, at);
        else
            y = virbuild_insn_append(e, vir::Op::Vsplat, wide, 0,
                                     virbuild_splat_pattern(e, rb, size), 0, 0);
        if (swap) {
            uint32_t t = x;

            x = y;
            y = t;
        }
        virbuild_vector_store(
            e, virbuild_insn_append(e, vir::Op::X86, wide, 0, x, y, code), wide,
            d);
        return true;
    }
    if (wide != vir::Type::Void && unary && op == lex::LexTokenMinus &&
        codegen_type_is_float(c, T(c, vt)->base)) {
        /* -a on a wide float vector: the sign bit flipped */
        auto sign_bits = static_cast<int64_t>(0x8000000000000000);

        if (codegen_type_size(c, T(c, vt)->base) == 4)
            sign_bits = static_cast<int64_t>(0x8000000080000000);
        uint32_t sign = virbuild_insn_append(
            e, vir::Op::Vsplat, wide, 0,
            virbuild_constant_integer(e, vir::Type::I64, sign_bits), 0, 0);

        virbuild_vector_store(
            e,
            virbuild_insn_append(e, vir::Op::X86, wide, 0,
                                 virbuild_vector_load(e, wide, 8, ra, at), sign,
                                 x64_x86_operator_code("pxor")),
            wide, d);
        return true;
    }
    int divide_shift = virbuild_divide_shift(e, op, vt, a_vector, b_vector, rb);

    if (wide != vir::Type::Void && divide_shift >= 0) {
        uint32_t code = 0;

        if (x64_x86_shift_code(e, lex::LexTokenGreaterGreater, vt, 0, &code)) {
            code &= 0xfff;
            if (wide == vir::Type::I64x4 || x64_x86_code_exists_on_zmm(code)) {
                uint32_t count = virbuild_insn_append(
                    e, vir::Op::Vinsert, vir::Type::I32x4, 0,
                    virbuild_insn_append(
                        e, vir::Op::Vsplat, vir::Type::I32x4, 0,
                        virbuild_constant_integer(e, vir::Type::I32, 0), 0, 0),
                    virbuild_constant_integer(e, vir::Type::I32, divide_shift),
                    0);

                virbuild_vector_store(
                    e,
                    virbuild_insn_append(
                        e, vir::Op::X86, wide, 0,
                        virbuild_vector_load(e, wide, 8, ra, at), count, code),
                    wide, d);
                return true;
            }
        }
    }
    if (wide != vir::Type::Void && !unary && a_vector != b_vector &&
        !floating_compare) {
        /* a wide vector and a scalar: the scalar in every lane (a shift: the
           count in the low lane of an xmm register) */
        uint32_t code = 0;
        bool swapped = false, shift = op == lex::LexTokenLessLess ||
                                      op == lex::LexTokenGreaterGreater;
        auto size = static_cast<unsigned>(codegen_type_size(c, T(c, vt)->base));
        bool known;

        if (shift)
            known = a_vector && x64_x86_shift_code(e, op, vt, 0, &code);
        else
            known = x64_x86_operation_code(e, op, vt, &code, &swapped);
        if (known && shift)
            code &= 0xfff;
        if (known &&
            (wide == vir::Type::I64x4 || x64_x86_code_exists_on_zmm(code))) {
            int scalar = ra, vector = rb;

            if (a_vector) {
                scalar = rb;
                vector = ra;
            }
            uint32_t splat;
            if (shift) {
                uint32_t zero = virbuild_insn_append(
                    e, vir::Op::Vsplat, vir::Type::I32x4, 0,
                    virbuild_constant_integer(e, vir::Type::I32, 0), 0, 0);

                splat = virbuild_insn_append(
                    e, vir::Op::Vinsert, vir::Type::I32x4, 0, zero,
                    virbuild_register_read(e, scalar, vir::Type::I32), 0);
            } else {
                splat = virbuild_insn_append(
                    e, vir::Op::Vsplat, wide, 0,
                    virbuild_splat_pattern(e, scalar, size), 0, 0);
            }
            uint32_t held = virbuild_vector_load(e, wide, 8, vector, at);
            uint32_t x = splat, y = held; /* the operands in source order */

            if (a_vector) {
                x = held;
                y = splat;
            }
            if (swapped) {
                uint32_t t = x;

                x = y;
                y = t;
            }
            virbuild_vector_store(
                e, virbuild_insn_append(e, vir::Op::X86, wide, 0, x, y, code),
                wide, d);
            return true;
        }
    }
    if (bytes == 32) {
        /* (both halves take the same path: nothing is done if the first has
           none) */
        if (!virbuild_vector_lanes(e, op, vt, a_vector, b_vector, ra, rb, whole,
                                   unary, at))
            return false;
        return virbuild_vector_lanes(e, op, vt, a_vector, b_vector, ra, rb,
                                     whole, unary, at + 16);
    }
    /* (a vector of another width is the walker's, lane by lane) */
    if (bytes != 16)
        return false;
    if (virbuild_vector_lanes(e, op, vt, a_vector, b_vector, ra, rb, whole,
                              unary, at))
        return true;
    if (!x64_vector_operation_exists(e, op, vt, a_vector, b_vector, unary))
        return false;
    virbuild_fail(e, VIRBUILD_FAILURE(vector_operation));
}

/* the walker's vector operation: whole registers, or several of them (a
   64-byte vector in an AVX2 function is two ymm operations) */
VPRIV bool virbuild_vector_operation(CodegenContext *e, int op,
                                     cc::AstQualifiedType vt, bool a_vector,
                                     bool b_vector, int ra, int rb,
                                     const CodegenLvalue *d, bool unary)
{
    cc::Context *c = e->compile_context;
    if (!CODEGEN_IS_X64(c))
        return false;
    unsigned bytes = static_cast<unsigned>(codegen_type_size(c, vt)),
             width = 16;
    cc::AstQualifiedType element = T(c, vt)->base;

    /* (the instructions below are for float and double lanes: a sign bit or a
       cmpps on _Float16, long double or __float128 lanes is wrong) */
    if (codegen_type_is_float(c, element) &&
        codegen_type_size(c, element) != 4 &&
        codegen_type_size(c, element) != 8)
        return false;
    if (bytes <= 16 || (bytes & (bytes - 1)))
        return virbuild_vector_operation_part(e, op, vt, bytes, 0, a_vector,
                                              b_vector, ra, rb, d, unary);
    if (virbuild_wide_type(e, 64) != vir::Type::Void)
        width = 64;
    else if (virbuild_wide_type(e, 32) != vir::Type::Void)
        width = 32;
    if (bytes <= width)
        return virbuild_vector_operation_part(e, op, vt, bytes, 0, a_vector,
                                              b_vector, ra, rb, d, unary);
    for (unsigned at = 0; at < bytes; at += width)
        if (!virbuild_vector_operation_part(e, op, vt, width,
                                            static_cast<int>(at), a_vector,
                                            b_vector, ra, rb, d, unary))
            return false; /* (nothing was emitted by a part that says no) */
    return true;
}
VPRIV bool virbuild_vector_shuffle(CodegenContext *e, const int *bytes, int ra,
                                   int rb, const CodegenLvalue *d)
{
    if (!CODEGEN_IS_X64(e->compile_context) ||
        !x64_vector_shuffle_exists(e, bytes))
        return false;
    X64X86Shuffle shuffle = {};
    if (!x64_x86_shuffle_code(e, bytes, &shuffle))
        virbuild_fail(e, VIRBUILD_FAILURE(vector_operation));
    virbuild_vector_shuffled(e, &shuffle, ra, rb, d);
    return true;
}
/* a builtin that works on each 128-bit part alone (AVX2, AVX-512): one
 * instruction on the whole vector when `wide` holds it, else on each half */
static CodegenValue virbuild_halved_builtin(CodegenContext *e, uint32_t n,
                                            uint32_t code, bool count,
                                            vir::Type wide)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);
    const uint32_t *arg = &c->lists[x->b];
    std::array<int, 2> r;
    for (unsigned i = 0; i < 2; i++) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
        r[i] = virbuild_walk_value_to_register(e, &v);
    }
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(
                           e, codegen_type_size(c, x->ty), 16)};
    if (count && wide != vir::Type::Void) {
        /* one VEX shift of the whole vector, the count in an xmm register
		 * (the simplifier puts a constant one in the instruction) */
        virbuild_vector_scalar(e, vir::Op::X86, code, wide, 8, r[0], r[1], 4,
                               false, &d, 0);
        for (int entry : r)
            virbuild_tfree(e, entry);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)virbuild_laddr(e, &d));
    }
    if (!count && wide != vir::Type::Void) { /* one VEX or EVEX instruction */
        virbuild_vector_binary(e, vir::Op::X86, code, wide, 8, r[0], r[1], &d,
                               0);
        for (int entry : r)
            virbuild_tfree(e, entry);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)virbuild_laddr(e, &d));
    }
    for (int at = 0; at < 32; at += 16) {
        CodegenLvalue to = d;
        to.offset += at;
        if (count)
            virbuild_vector_scalar(e, vir::Op::X86, code, vir::Type::I64x2, 8,
                                   r[0], r[1], 4, false, &to, at);
        else
            virbuild_vector_binary(e, vir::Op::X86, code, vir::Type::I64x2, 8,
                                   r[0], r[1], &to, at);
    }
    for (int entry : r)
        virbuild_tfree(e, entry);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)virbuild_laddr(e, &d));
}

/* the stencils on 8 or 16 floats that are one instruction of a whole ymm or
   zmm register: max, min, sqrt, round, and the fused multiply-add (all
   lanes, the current rounding).  False: not one of them */
static bool virbuild_float_builtin(CodegenContext *e, uint32_t n,
                                   CodegenValue *result)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);
    if (x->aux != cc::CcBuiltinX86Stencil || !x->c ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    uint64_t bytes = codegen_type_size(c, x->ty);
    vir::Type wide = vir::Type::Void;
    if (bytes == 32 || bytes == 64)
        wide = virbuild_wide_type(e, bytes);
    if (bytes == 16 && !x64_target_has_no_simd(e))
        wide = vir::Type::I64x2; /* (only the square root below) */
    /* (whole zmm float operations need AVX-512F alone, not the BW that
       VIR's other 64-byte values want) */
    bool foundation_only = false;
    if (bytes == 64 && wide == vir::Type::Void &&
        x86_feature_has(cc::x86_features_get(c, e->walk_state->function_symbol),
                        X86_FEATURE_AVX512F)) {
        wide = vir::Type::I64x8;
        foundation_only = true;
    }
    if (wide == vir::Type::Void)
        return false;
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;
    const char *name =
        x64_x86_stencil_name(static_cast<unsigned>(c->ipool[N(arg[count])->a]));
    auto constant = [&](unsigned i, int64_t *out) {
        cc::Value value;
        if (!x64_x86_constant_argument(e, arg[i], &value))
            return false;
        *out = static_cast<int64_t>(value.i);
        return true;
    };
    /* a name's spelling at this width: ymm 256, zmm 512 */
    std::array<char, 64> spelled;
    const char *ymm_or_zmm = "512", *lanes = "64";
    if (bytes == 32) {
        ymm_or_zmm = "256";
        lanes = "32";
    } else if (bytes == 16) {
        ymm_or_zmm = "128";
        lanes = "16";
    }
    auto is = [&](const char *pattern) {
        snprintf(spelled.data(), sizeof spelled, pattern, ymm_or_zmm, lanes);
        return !strcmp(name, spelled.data());
    };
    const char *mnemonic = nullptr;
    unsigned operands = 2;
    uint32_t bits = 0;
    int64_t rounding = 0, mask = 0, control = 0;
    bool fused = false, blend = false, swap_operands = false;
    uint32_t select = 0;
    /* (the AVX-512 forms take the rounding mode; 4 is the current one) */
    if ((is("ia32_maxps%s") && bytes == 32 && count == 2) ||
        (is("ia32_maxps%s") && count == 3 && constant(2, &rounding) &&
         rounding == 4)) {
        mnemonic = "maxps";
    } else if ((is("ia32_minps%s") && bytes == 32 && count == 2) ||
               (is("ia32_minps%s") && count == 3 && constant(2, &rounding) &&
                rounding == 4)) {
        mnemonic = "minps";
    } else if (bytes == 64 && is("elementwise_popcount/%.0s%si1/1") &&
               count == 1 &&
               x86_feature_has(
                   cc::x86_features_get(c, e->walk_state->function_symbol),
                   X86_FEATURE_AVX512BITALG)) {
        /* (AVX512_BITALG's vpopcntb on the whole zmm) */
        mnemonic = "popcntb";
        operands = 1;
        bits = X64X86Unary;
    } else if (is("elementwise_sqrt/%.0s%sf4/1") && count == 1) {
        mnemonic = "sqrtps";
        operands = 1;
        bits = X64X86Unary;
    } else if (bytes == 32 && !strcmp(name, "ia32_roundps256") && count == 2 &&
               constant(1, &control)) {
        mnemonic = "roundps";
        operands = 1;
        bits = X64X86Unary | X64X86Immediate |
               static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 64 && !strcmp(name, "ia32_rndscaleps_mask") &&
               count == 5 && constant(1, &control) && constant(3, &mask) &&
               (mask & 0xffff) == 0xffff && constant(4, &rounding) &&
               rounding == 4) {
        mnemonic = "rndscaleps";
        operands = 1;
        bits = X64X86Unary | X64X86Immediate |
               static_cast<uint32_t>(control & 0xff) << 16;
    } else if ((bytes == 32 && !strcmp(name, "ia32_cvtps2dq256") &&
                count == 1) ||
               (bytes == 64 && !strcmp(name, "ia32_cvtps2dq512_mask") &&
                count == 4 && constant(2, &mask) && (mask & 0xffff) == 0xffff &&
                constant(3, &rounding) && rounding == 4)) {
        mnemonic = "cvtps2dq";
        operands = 1;
        bits = X64X86Unary;
    } else if ((bytes == 32 && !strcmp(name, "ia32_rcpps256") && count == 1) ||
               (bytes == 64 && !strcmp(name, "ia32_rcp14ps512_mask") &&
                count == 3 && constant(2, &mask) &&
                (mask & 0xffff) == 0xffff)) {
        mnemonic = "rcpps";
        if (bytes == 64)
            mnemonic = "rcp14ps";
        operands = 1;
        bits = X64X86Unary;
    } else if ((bytes == 32 && !strcmp(name, "ia32_rsqrtps256") &&
                count == 1) ||
               (bytes == 64 && !strcmp(name, "ia32_rsqrt14ps512_mask") &&
                count == 3 && constant(2, &mask) &&
                (mask & 0xffff) == 0xffff)) {
        mnemonic = "rsqrtps";
        if (bytes == 64)
            mnemonic = "rsqrt14ps";
        operands = 1;
        bits = X64X86Unary;
    } else if (bytes == 32 &&
               (!strcmp(name, "ia32_cmpps256") ||
                !strcmp(name, "ia32_cmppd256")) &&
               count == 3 && constant(2, &control) && control >= 0 &&
               control < 32) {
        mnemonic = "cmpps";
        if (!strcmp(name, "ia32_cmppd256"))
            mnemonic = "cmppd";
        bits = X64X86Immediate | static_cast<uint32_t>(control) << 16;
    } else if (bytes == 32 && !strcmp(name, "ia32_permdi256") && count == 2 &&
               constant(1, &control)) {
        mnemonic = "permq";
        operands = 1;
        bits = X64X86Unary | X64X86Immediate |
               static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 64 && count == 2 &&
               (!strcmp(name, "ia32_permvardf512") ||
                !strcmp(name, "ia32_permvardi512") ||
                !strcmp(name, "ia32_permvarsf512") ||
                !strcmp(name, "ia32_permvarsi512"))) {
        /* the data, the indices: the instruction names the indices first */
        mnemonic = "permpd";
        if (!strcmp(name, "ia32_permvardi512"))
            mnemonic = "permq";
        else if (!strcmp(name, "ia32_permvarsf512"))
            mnemonic = "permps";
        else if (!strcmp(name, "ia32_permvarsi512"))
            mnemonic = "permd";
        swap_operands = true;
    } else if (bytes == 32 && !strcmp(name, "ia32_pblendd256") && count == 3 &&
               constant(2, &control)) {
        mnemonic = "pblendd";
        bits = X64X86Immediate | static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 32 &&
               (!strcmp(name, "ia32_permti256") ||
                !strcmp(name, "ia32_vperm2f128_ps256")) &&
               count == 3 && constant(2, &control)) {
        mnemonic = "perm2i128";
        if (!strcmp(name, "ia32_vperm2f128_ps256"))
            mnemonic = "perm2f128";
        bits = X64X86Immediate | static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 64 && count == 3 &&
               (!strcmp(name, "ia32_selectps_512") ||
                !strcmp(name, "ia32_selectd_512"))) {
        /* mask, the lanes where it is set, the others */
        operands = 3;
        fused = true;
        select = vir::VirInsnFlagDotMaskBlendPs;
        if (!strcmp(name, "ia32_selectd_512"))
            select = vir::VirInsnFlagDotMaskBlendD;
    } else if (bytes == 32 && !strcmp(name, "ia32_blendvps256") && count == 3) {
        operands = 3;
        fused = true;
        blend = true;
    } else if (bytes == 64 && !strcmp(name, "ia32_vpermi2varpd512") &&
               count == 3) {
        operands = 3;
        fused = true;
        select = vir::VirInsnFlagDotPermi2pd;
    } else if (is("elementwise_fma/%.0s%sf4/3") && count == 3) {
        operands = 3;
        fused = true;
    } else {
        return false;
    }
    if (bytes == 16 && (fused || strcmp(mnemonic, "sqrtps")))
        return false;
    if (foundation_only &&
        ((fused && select != vir::VirInsnFlagDotPermi2pd) || swap_operands))
        return false;
    std::array<int, 3> r = {-1, -1, -1};
    for (unsigned i = 0; i < operands; i++) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
        r[i] = virbuild_walk_value_to_register(e, &v);
    }
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};
    if (fused) { /* a * b + c: c accumulates */
        std::array<uint32_t, 3> value;
        for (int i = 0; i < 3; i++)
            if (!select || select == vir::VirInsnFlagDotPermi2pd ||
                i) /* (the mask is a number, not a vector) */
                value[static_cast<size_t>(i)] = virbuild_vector_load(
                    e, wide, 8, r[static_cast<size_t>(i)], 0);
        uint32_t sum;
        if (select == vir::VirInsnFlagDotPermi2pd) {
            /* (vpermi2pd writes over the indices: they accumulate) */
            sum = virbuild_insn_append(e, vir::Op::X86Dot, wide, select,
                                       value[1], value[0], value[2]);
        } else if (select) {
            uint32_t mask_bits =
                virbuild_register_read(e, r[0], vir::Type::I32);

            sum = virbuild_insn_append(e, vir::Op::X86Dot, wide, select,
                                       value[2], value[1], mask_bits);
        } else if (blend) /* a, b, mask: b where the mask's sign bit is set */
            sum = virbuild_insn_append(e, vir::Op::X86Dot, wide,
                                       vir::VirInsnFlagDotBlend, value[0],
                                       value[1], value[2]);
        else
            sum = virbuild_insn_append(e, vir::Op::X86Dot, wide,
                                       vir::VirInsnFlagDotFma, value[2],
                                       value[0], value[1]);
        virbuild_vector_store(e, sum, wide, &d);
    } else {
        if (swap_operands) {
            int t = r[0];

            r[0] = r[1];
            r[1] = t;
        }
        virbuild_vector_binary(e, vir::Op::X86,
                               x64_x86_operator_code(mnemonic) | bits, wide, 8,
                               r[0], r[1], &d, 0);
    }
    for (unsigned i = 0; i < operands; i++)
        virbuild_tfree(e, r[i]);
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)virbuild_laddr(e, &d));
    return true;
}

/* builtins between two widths of vector: vextractf128, vextracti64x4 (a
   half), vcvtph2ps and vcvtps2ph (half floats; the rounding the current one) */
static bool virbuild_half_builtin(CodegenContext *e, uint32_t n,
                                  CodegenValue *result)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);

    if (x->aux != cc::CcBuiltinX86Stencil || x->c < 2 ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;
    const char *name =
        x64_x86_stencil_name(static_cast<unsigned>(c->ipool[N(arg[count])->a]));
    uint64_t bytes = codegen_type_size(c, x->ty);
    const char *mnemonic = nullptr;
    vir::Type source_type = vir::Type::Void, result_type = vir::Type::Void;
    uint32_t bits = X64X86Unary;
    int immediate_arg = -1, mask_arg = -1, rounding_arg = -1;

    if (bytes == 16 && !strcmp(name, "ia32_vextractf128_si256") && count == 2) {
        mnemonic = "extractf128";
        source_type = virbuild_wide_type(e, 32);
        result_type = vir::Type::I64x2;
        immediate_arg = 1;
    } else if (bytes == 32 && !strcmp(name, "ia32_extracti64x4_mask") &&
               count == 4) {
        mnemonic = "extracti64x4";
        source_type = virbuild_wide_type(e, 64);
        result_type = virbuild_wide_type(e, 32);
        immediate_arg = 1;
        mask_arg = 3;
    } else if (bytes == 32 && !strcmp(name, "ia32_extracti32x8_mask") &&
               count == 4) {
        mnemonic = "extracti32x8";
        source_type = virbuild_wide_type(e, 64);
        result_type = virbuild_wide_type(e, 32);
        immediate_arg = 1;
        mask_arg = 3;
    } else if (bytes == 32 && !strcmp(name, "ia32_pmovdw512_mask") &&
               count == 3) {
        mnemonic = "pmovdw";
        source_type = virbuild_wide_type(e, 64);
        result_type = virbuild_wide_type(e, 32);
        mask_arg = 2;
    } else if (bytes == 32 && !strcmp(name, "ia32_vcvtph2ps256") &&
               count == 1) {
        mnemonic = "cvtph2ps";
        source_type = vir::Type::I64x2;
        result_type = virbuild_wide_type(e, 32);
    } else if (bytes == 64 && !strcmp(name, "ia32_vcvtph2ps512_mask") &&
               count == 4) {
        mnemonic = "cvtph2ps";
        source_type = virbuild_wide_type(e, 32);
        result_type = virbuild_wide_type(e, 64);
        mask_arg = 2;
        rounding_arg = 3;
    } else if (bytes == 16 && !strcmp(name, "ia32_vcvtps2ph256") &&
               count == 2) {
        mnemonic = "cvtps2ph";
        source_type = virbuild_wide_type(e, 32);
        result_type = vir::Type::I64x2;
        immediate_arg = 1;
    } else if (bytes == 32 && !strcmp(name, "ia32_vcvtps2ph512_mask") &&
               count == 4) {
        mnemonic = "cvtps2ph";
        source_type = virbuild_wide_type(e, 64);
        result_type = virbuild_wide_type(e, 32);
        immediate_arg = 1;
        mask_arg = 3;
    } else if (bytes == 16 && !strcmp(name, "ia32_cvttpd2dq256") &&
               count == 1) {
        mnemonic = "cvttpd2dq";
        source_type = virbuild_wide_type(e, 32);
        result_type = vir::Type::I64x2;
    }
    if (!mnemonic || source_type == vir::Type::Void ||
        result_type == vir::Type::Void)
        return false;
    cc::Value value;
    int64_t index = 0;

    if (immediate_arg >= 0) {
        if (!x64_x86_constant_argument(e, arg[immediate_arg], &value))
            return false;
        index = static_cast<int64_t>(value.i);
        if (!strcmp(mnemonic, "cvtps2ph"))
            index &= 7;
        else
            index &= 1;
        bits |= X64X86Immediate | static_cast<uint32_t>(index) << 16;
    }
    if (mask_arg >= 0) { /* (unmasked only: the 16 or 8 low bits all set) */
        int64_t full = 0xffff;

        if (bytes == 32 && !strcmp(mnemonic, "extracti64x4"))
            full = 0xf;
        if (bytes == 32 && (!strcmp(mnemonic, "cvtps2ph") ||
                            !strcmp(mnemonic, "extracti32x8")))
            full = 0xff;
        if (!x64_x86_constant_argument(e, arg[mask_arg], &value) ||
            (static_cast<int64_t>(value.i) & full) != full)
            return false;
    }
    if (rounding_arg >= 0 &&
        (!x64_x86_constant_argument(e, arg[rounding_arg], &value) ||
         value.i != 4))
        return false;
    CodegenValue v = virbuild_walk_value_emit(e, arg[0]);
    int r = virbuild_walk_value_to_register(e, &v);
    uint32_t held = virbuild_vector_load(e, source_type, 8, r, 0);
    uint32_t half =
        virbuild_insn_append(e, vir::Op::X86, result_type, 0, held, held,
                             x64_x86_operator_code(mnemonic) | bits);
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};

    virbuild_vector_store(e, half, result_type, &d);
    virbuild_tfree(e, r);
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)virbuild_laddr(e, &d));
    return true;
}

/* vinsertf128, vinsertf32x4, vinsertf64x4, vinserti64x4: a narrower vector
   in place of one part of a wider one */
static bool virbuild_insert_builtin(CodegenContext *e, uint32_t n,
                                    CodegenValue *result)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);

    if (x->aux != cc::CcBuiltinX86Stencil || x->c != 4 ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    const uint32_t *arg = &c->lists[x->b];
    const char *name =
        x64_x86_stencil_name(static_cast<unsigned>(c->ipool[N(arg[3])->a]));
    uint64_t bytes = codegen_type_size(c, x->ty);
    const char *mnemonic = nullptr;
    vir::Type narrow_type = vir::Type::Void;

    if (bytes == 32 && (!strcmp(name, "ia32_vinsertf128_ps256") ||
                        !strcmp(name, "ia32_vinsertf128_si256") ||
                        !strcmp(name, "ia32_insert128i256"))) {
        mnemonic = "insertf128";
        narrow_type = vir::Type::I64x2;
    } else if (bytes == 64 && !strcmp(name, "ia32_insertf32x4")) {
        mnemonic = "insertf32x4";
        narrow_type = vir::Type::I64x2;
    } else if (bytes == 64 && !strcmp(name, "ia32_insertf64x4")) {
        mnemonic = "insertf64x4";
        narrow_type = virbuild_wide_type(e, 32);
    } else if (bytes == 64 && !strcmp(name, "ia32_inserti64x4")) {
        mnemonic = "inserti64x4";
        narrow_type = virbuild_wide_type(e, 32);
    }
    vir::Type wide = virbuild_wide_type(e, bytes);
    cc::Value index;

    if (!mnemonic || narrow_type == vir::Type::Void ||
        wide == vir::Type::Void ||
        !x64_x86_constant_argument(e, arg[2], &index))
        return false;
    CodegenValue va = virbuild_walk_value_emit(e, arg[0]);
    CodegenValue vb = virbuild_walk_value_emit(e, arg[1]);
    int ra = virbuild_walk_value_to_register(e, &va);
    int rb = virbuild_walk_value_to_register(e, &vb);
    uint32_t whole = virbuild_vector_load(e, wide, 8, ra, 0);
    uint32_t part = virbuild_vector_load(e, narrow_type, 8, rb, 0);
    uint32_t mask_bits = 1;

    if (bytes == 64 && narrow_type == vir::Type::I64x2)
        mask_bits = 3;
    uint32_t value = virbuild_insn_append(
        e, vir::Op::X86, wide, 0, whole, part,
        x64_x86_operator_code(mnemonic) | X64X86Immediate |
            static_cast<uint32_t>(index.i & mask_bits) << 16);
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};

    virbuild_vector_store(e, value, wide, &d);
    virbuild_tfree(e, ra);
    virbuild_tfree(e, rb);
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)virbuild_laddr(e, &d));
    return true;
}

/* the gathers of every lane (mask all ones): vpgatherdd, vgatherdps,
   vpgatherdq, vgatherdpd; the scale a constant */
static bool virbuild_gather_builtin(CodegenContext *e, uint32_t n,
                                    CodegenValue *result)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);

    if (x->aux != cc::CcBuiltinX86Stencil || x->c != 6 ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    const uint32_t *arg = &c->lists[x->b];
    const char *name =
        x64_x86_stencil_name(static_cast<unsigned>(c->ipool[N(arg[5])->a]));
    uint64_t bytes = codegen_type_size(c, x->ty);
    const char *mnemonic = nullptr;
    bool zmm = bytes == 64;

    if (!strcmp(name, "ia32_gathersiv16si") ||
        !strcmp(name, "ia32_gatherd_d256") ||
        !strcmp(name, "ia32_gathersiv8di") ||
        !strcmp(name, "ia32_gatherd_q256"))
        mnemonic = "pgatherdd";
    if (!strcmp(name, "ia32_gathersiv16sf") ||
        !strcmp(name, "ia32_gatherd_ps256"))
        mnemonic = "gatherdps";
    if (!strcmp(name, "ia32_gathersiv8di") ||
        !strcmp(name, "ia32_gatherd_q256"))
        mnemonic = "pgatherdq";
    if (!mnemonic || (bytes != 32 && bytes != 64))
        return false;
    vir::Type wide = virbuild_wide_type(e, bytes);
    cc::Value scale, mask;

    if (wide == vir::Type::Void ||
        !x64_x86_constant_argument(e, arg[4], &scale) ||
        (scale.i != 1 && scale.i != 2 && scale.i != 4 && scale.i != 8))
        return false;
    if (!zmm) {
        /* (the VEX forms take a vector mask: set1(-1), or cmp_ps(zero, zero,
           equal), all ones, is the plain gather) */
        uint32_t m = arg[3];

        while (N(m)->op == cc::AstNodeCast)
            m = N(m)->a;
        cc::Value minus_one;
        bool all_ones = false;

        if (N(m)->op == cc::AstNodeCall && N(m)->c == 1 &&
            cc::eval(c, c->lists[N(m)->b], &minus_one) &&
            minus_one.kind == cc::CcValueInteger && minus_one.i == -1)
            all_ones = true;
        if (N(m)->op == cc::AstNodeBuiltin && N(m)->c == 4) {
            const uint32_t *ma = &c->lists[N(m)->b];
            cc::Value predicate;
            uint32_t za = ma[0], zb = ma[1];

            while (N(za)->op == cc::AstNodeCast)
                za = N(za)->a;
            while (N(zb)->op == cc::AstNodeCast)
                zb = N(zb)->a;
            /* (cmpps256 of two equal zeros, predicate 0: equal) */
            all_ones = x64_x86_constant_argument(e, ma[2], &predicate) &&
                       predicate.i == 0 && N(za)->op == cc::AstNodeCall &&
                       N(zb)->op == cc::AstNodeCall && N(za)->c == 0 &&
                       N(zb)->c == 0 && N(N(za)->a)->op == N(N(zb)->a)->op;
        }
        if (N(m)->op == cc::AstNodeVariable &&
            N(m)->a == e->walk_state->last_all_ones_vector_sym)
            all_ones = true;
        if (!all_ones)
            return false;
    } else {
        /* (the instruction's own mask is all ones: the argument must be too) */
        int64_t all = 0xffff;

        if (!strcmp(mnemonic, "pgatherdq"))
            all = 0xff;
        if (!x64_x86_constant_argument(e, arg[3], &mask) ||
            (static_cast<int64_t>(mask.i) & all) != all)
            return false;
    }
    /* the index vector: as wide as the result, or half of it for qwords */
    uint64_t index_bytes = bytes;

    if (!strcmp(mnemonic, "pgatherdq"))
        index_bytes = bytes / 2;
    vir::Type index_type = wide;

    if (index_bytes == 16)
        index_type = vir::Type::I64x2;
    else if (index_bytes == 32)
        index_type = virbuild_wide_type(e, 32);
    if (index_type == vir::Type::Void)
        return false;
    CodegenValue vb = virbuild_walk_value_emit(e, arg[1]);
    CodegenValue vi = virbuild_walk_value_emit(e, arg[2]);
    int rb = virbuild_walk_value_to_register(e, &vb);
    int ri = virbuild_walk_value_to_register(e, &vi);
    uint32_t base = virbuild_register_read(e, rb, vir::Type::Ptr);
    uint32_t index = virbuild_vector_load(e, index_type, 8, ri, 0);
    uint32_t value =
        virbuild_insn_append(e, vir::Op::X86Gather, wide, 0, index, base,
                             x64_x86_operator_code(mnemonic) | X64X86Immediate |
                                 static_cast<uint32_t>(scale.i) << 16);
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};

    virbuild_vector_store(e, value, wide, &d);
    virbuild_tfree(e, rb);
    virbuild_tfree(e, ri);
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)virbuild_laddr(e, &d));
    return true;
}

/* a builtin that is clang's code for it (a stencil, tools/gen-x86stencils.py):
   the result and the operands in one frame block at multiples of 16 (the
   result first), its address in rdi, then an asm of the code
   (x64_x86_stencil_append) that clobbers what a call does */
namespace codegen
{
static CodegenValue virbuild_x86_stencil(CodegenContext *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;

    x64_x86_stencil_check(e, n);
    uint64_t result_size = 0;
    if (KIND(c, x->ty) != cc::AstTypeVoid)
        result_size =
            (codegen_type_size(c, x->ty) + 15) & ~static_cast<uint64_t>(15);
    uint64_t size = result_size;
    for (unsigned i = 0; i < count; i++)
        if (x64_x86_stencil_operand(e, n, i))
            size += (codegen_type_size(c, N(arg[i])->ty) + 15) &
                    ~static_cast<uint64_t>(15);
    if (!size)
        size = 16;
    CodegenLvalue block = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset = virbuild_walk_slot_temporary(e, size, 16)};
    CodegenLvalue operand = block;
    operand.offset += static_cast<int64_t>(result_size);
    for (unsigned i = 0; i < count; i++) {
        if (!x64_x86_stencil_operand(e, n, i))
            continue;
        cc::AstQualifiedType t = N(arg[i])->ty;
        virbuild_walk_initializer_emit(e, &operand, t, arg[i]);
        operand.offset += static_cast<int64_t>((codegen_type_size(c, t) + 15) &
                                               ~static_cast<uint64_t>(15));
    }
    int address = virbuild_laddr(e, &block);
    uint32_t value = virbuild_register_read(e, address, vir::Type::Ptr);
    virbuild_tfree(e, address);
    /* rdi in; every caller-saved register clobbered, rdi too */
    uint32_t integer = (1u << Rax) | (1u << Rcx) | (1u << Rdx) | (1u << Rsi) |
                       (1u << Rdi) | (1u << R8) | (1u << R9) | (1u << R10) |
                       (1u << R11);
    uint32_t words[5] = {
        0, 1, vir_asm_descriptor(0, Rdi, codegen::A64AsmOperandRegister),
        integer, UINT32_MAX};
    std::array<uint32_t, 2> values = {1, value};
    uint32_t b = virbuild_extra_append(e, words, 5);
    uint32_t vs = virbuild_extra_append(e, values.data(), 2);
    virbuild_insn_append(e, vir::Op::Asm, vir::Type::Void, 0,
                         codegen::VIR_ASM_STENCIL | n, b, vs);
    if (!result_size)
        return codegen_value_constant(0);
    return virbuild_walk_lvalue_reload(e, &block, x->ty);
}
} // namespace codegen

/* a builtin that is one instruction on vector values: its result in a
   temporary, as the walker holds vectors */
VPRIV CodegenValue virbuild_x86_instruction(CodegenContext *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);
    uint32_t code = 0;
    unsigned operands = 0;

    CodegenValue whole;
    if (CODEGEN_IS_X64(c) && x->aux == cc::CcBuiltinX86Stencil && x->c == 3 &&
        !codegen_type_is_vector(c, x->ty) &&
        virbuild_wide_type(e, 32) != vir::Type::Void) {
        const uint32_t *arg = &c->lists[x->b];
        const char *name =
            x64_x86_stencil_name(static_cast<unsigned>(c->ipool[N(arg[2])->a]));
        if (!strcmp(name, "ia32_ptestz256") ||
            !strcmp(name, "ia32_ptestc256")) {
            const char *mnemonic = "ptestz";
            if (!strcmp(name, "ia32_ptestc256"))
                mnemonic = "ptestc";
            std::array<uint32_t, 2> value;
            for (unsigned i = 0; i < 2; i++) {
                CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
                int r = virbuild_walk_value_to_register(e, &v);
                value[i] = virbuild_vector_load(e, vir::Type::I64x4, 8, r, 0);
                virbuild_tfree(e, r);
            }
            int result = virbuild_treg(e);
            virbuild_register_write(
                e, result,
                virbuild_insn_append(e, vir::Op::X86, vir::Type::I32, 0,
                                     value[0], value[1],
                                     x64_x86_operator_code(mnemonic)));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = (uint8_t)result);
        }
    }
    if (CODEGEN_IS_X64(c) && (virbuild_float_builtin(e, n, &whole) ||
                              virbuild_half_builtin(e, n, &whole) ||
                              virbuild_insert_builtin(e, n, &whole) ||
                              virbuild_gather_builtin(e, n, &whole)))
        return whole;
    int crossing = 0;
    if (CODEGEN_IS_X64(c))
        crossing = x64_x86_crossing_builtin(e, n);
    if (crossing == 8) { /* vpdpbusd */
        const uint32_t *argument = &c->lists[x->b];
        std::array<int, 3> r;

        for (unsigned i = 0; i < 3; i++) {
            CodegenValue v = virbuild_walk_value_emit(e, argument[i]);

            r[i] = virbuild_walk_value_to_register(e, &v);
        }
        uint64_t bytes = codegen_type_size(c, x->ty);
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset =
                               virbuild_walk_slot_temporary(e, bytes, 16)};
        virbuild_vector_dot(e, virbuild_wide_type(e, bytes), r.data(), &d);
        for (int entry : r)
            virbuild_tfree(e, entry);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)virbuild_laddr(e, &d));
    }
    if ((crossing >= 9 && crossing <= 11) ||
        crossing >= 13) { /* 16 dwords compared to a mask */
        const uint32_t *argument = &c->lists[x->b];
        std::array<uint32_t, 2> value;
        const char *mnemonic = "pcmpgtd";

        if (crossing == 10 || crossing == 13)
            mnemonic = "pcmpeqd";
        for (unsigned i = 0; i < 2; i++) {
            CodegenValue v = virbuild_walk_value_emit(e, argument[i]);
            int r = virbuild_walk_value_to_register(e, &v);

            value[i] = virbuild_vector_load(e, vir::Type::I64x8, 8, r, 0);
            virbuild_tfree(e, r);
        }
        if (crossing == 11 || crossing == 15) { /* a < b as b > a */
            uint32_t swap = value[0];

            value[0] = value[1];
            value[1] = swap;
        }
        int result = virbuild_treg(e);

        uint32_t bits =
            virbuild_insn_append(e, vir::Op::X86, vir::Type::I32, 0, value[0],
                                 value[1], x64_x86_operator_code(mnemonic));
        if (crossing >= 13) /* the 16 mask bits inverted */
            bits = virbuild_insn_append(
                e, vir::Op::Xor, vir::Type::I32, 0, bits,
                virbuild_constant_integer(e, vir::Type::I32, 0xffff), 0);
        virbuild_register_write(e, result, bits);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)result);
    }
    if (crossing >= 4 && crossing <= 7) { /* pext, pdep of 4 or 8 bytes */
        const uint32_t *argument = &c->lists[x->b];
        vir::Type type = vir::Type::I32;
        std::array<uint32_t, 2> value;
        const char *mnemonic = "pext";

        if (crossing & 1)
            type = vir::Type::I64;
        if (crossing >= 6)
            mnemonic = "pdep";
        for (unsigned i = 0; i < 2; i++) {
            CodegenValue v = virbuild_walk_value_emit(e, argument[i]);

            value[i] = virbuild_walker_value_get(e, &v, type);
            if (v.kind == CodegenValueRegister)
                virbuild_tfree(e, v.register_number);
        }
        int result = virbuild_treg(e);

        virbuild_register_write(
            e, result,
            virbuild_insn_append(e, vir::Op::X86, type, 0, value[0], value[1],
                                 x64_x86_operator_code(mnemonic)));
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)result);
    }
    if (crossing) {
        const uint32_t *argument = &c->lists[x->b];
        CodegenValue v = virbuild_walk_value_emit(e, argument[0]);
        int ra = virbuild_walk_value_to_register(e, &v);
        if (crossing == 1) {
            int result = virbuild_treg(e);

            if (virbuild_wide_type(e, 32) !=
                vir::Type::Void) { /* vmovmskps on all of it */
                uint32_t value =
                    virbuild_vector_load(e, vir::Type::I64x4, 8, ra, 0);

                virbuild_register_write(
                    e, result,
                    virbuild_insn_append(e, vir::Op::X86, vir::Type::I32, 0,
                                         value, value,
                                         x64_x86_operator_code("movmskps")));
            } else {
                virbuild_register_write(e, result,
                                        virbuild_vector_sign_bits(e, ra));
            }
            virbuild_tfree(e, ra);
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = (uint8_t)result);
        }
        if (crossing == 3) {
            /* a half: its 16 bytes */
            cc::Value half;
            if (!cc::eval(c, argument[1], &half) ||
                half.kind != cc::CcValueInteger)
                virbuild_fail(e, VIRBUILD_FAILURE(vector_operation));
            CodegenLvalue part = {.kind = CodegenLvalueFrame,
                                  .align = 16,
                                  .offset =
                                      virbuild_walk_slot_temporary(e, 16, 16)};
            virbuild_vector_half(e, ra, 16 * static_cast<int>(half.i & 1),
                                 &part);
            virbuild_tfree(e, ra);
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number =
                                   (uint8_t)virbuild_laddr(e, &part));
        }
        CodegenValue w = virbuild_walk_value_emit(e, argument[1]);
        int rb = virbuild_walk_value_to_register(e, &w);
        CodegenLvalue out = {.kind = CodegenLvalueFrame,
                             .align = 16,
                             .offset = virbuild_walk_slot_temporary(e, 32, 16)};
        if ((crossing == 2 || crossing == 12) &&
            virbuild_wide_type(e, 32) != vir::Type::Void) {
            const char *permute = "permd";

            if (crossing == 12)
                permute = "permps";
            /* the indices, then the vector they pick from */
            virbuild_vector_binary(e, vir::Op::X86,
                                   x64_x86_operator_code(permute),
                                   vir::Type::I64x4, 8, rb, ra, &out, 0);
        } else {
            virbuild_vector_permute(e, ra, rb, &out);
        }
        virbuild_tfree(e, ra);
        virbuild_tfree(e, rb);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)virbuild_laddr(e, &out));
    }
    bool count = false;
    if (CODEGEN_IS_X64(c) && codegen_type_is_vector(c, x->ty) &&
        codegen_type_size(c, x->ty) >= 32 &&
        x64_x86_halved_code(e, n, &code, &count)) {
        vir::Type wide = virbuild_wide_type(e, codegen_type_size(c, x->ty));

        /* (a 64-byte one the function cannot hold whole stays a stencil) */
        if (wide != vir::Type::Void || codegen_type_size(c, x->ty) == 32)
            return virbuild_halved_builtin(e, n, code, count, wide);
    }

    /* vmovmskps of a whole ymm register */
    if (CODEGEN_IS_X64(c) && x->aux == cc::CcBuiltinX86Stencil && x->c == 2 &&
        !codegen_type_is_vector(c, x->ty) &&
        !strcmp(x64_x86_stencil_name(
                    static_cast<unsigned>(c->ipool[N(c->lists[x->b + 1])->a])),
                "ia32_movmskps256") &&
        virbuild_wide_type(e, 32) != vir::Type::Void) {
        uint32_t movmsk;
        if (codegen::x64_x86_operator_code("movmskps", &movmsk)) {
            CodegenValue v = virbuild_walk_value_emit(e, c->lists[x->b]);
            int ra = virbuild_walk_value_to_register(e, &v);
            uint32_t value =
                virbuild_vector_load(e, vir::Type::I64x4, 8, ra, 0);
            int result = virbuild_treg(e);
            virbuild_register_write(e, result,
                                    virbuild_insn_append(e, vir::Op::X86,
                                                         vir::Type::I32, 0,
                                                         value, value, movmsk));
            virbuild_tfree(e, ra);
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = (uint8_t)result);
        }
    }
    /* movmsk and pmovmskb: a 16-byte vector to a general register */
    if (CODEGEN_IS_X64(c) && !codegen_type_is_vector(c, x->ty) &&
        x64_x86_builtin_code(e, n, &code, &operands) && operands == 1) {
        const uint32_t *arg = &c->lists[x->b];
        cc::AstQualifiedType at = N(arg[0])->ty;

        if (codegen_type_is_vector(c, at) && codegen_type_size(c, at) == 16 &&
            codegen_type_size(c, x->ty) == 4) {
            CodegenValue v = virbuild_walk_value_emit(e, arg[0]);
            int ra = virbuild_walk_value_to_register(e, &v);
            int lane = 0;
            vir::Type type = virbuild_vector_type(e, at, &lane);
            uint32_t value = virbuild_vector_load(e, type, lane, ra, 0);
            int result = virbuild_treg(e);

            virbuild_register_write(e, result,
                                    virbuild_insn_append(e, vir::Op::X86,
                                                         vir::Type::I32, 0,
                                                         value, value, code));
            virbuild_tfree(e, ra);
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = (uint8_t)result);
        }
    }
    if (x->aux == cc::CcBuiltinX86Stencil && x->c &&
        e->vir_builder->failure_detail[0] == 0) {
        /* (-fvir-stats names the builtin a function fails on) */
        const uint32_t *aa = &c->lists[x->b];
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail, "%s",
                 x64_x86_stencil_name(
                     static_cast<unsigned>(c->ipool[N(aa[x->c - 1])->a])));
    }
    if (!CODEGEN_IS_X64(c))
        virbuild_fail(e, VIRBUILD_FAILURE(vector_operation));
    /* 16 bytes, or the whole of a 256- or 512-bit register the function may
       use: then every operand as wide as the result; anything else of a
       stencil is clang's code for it */
    uint64_t bytes = codegen_type_size(c, x->ty);
    vir::Type wide = vir::Type::Void;
    bool whole_registers = codegen_type_is_vector(c, x->ty) &&
                           x64_x86_builtin_code(e, n, &code, &operands);
    if (bytes == 32 || bytes == 64)
        wide = virbuild_wide_type(e, bytes);
    if (bytes != 16 && wide == vir::Type::Void)
        whole_registers = false;

    const uint32_t *arg = &c->lists[x->b];
    std::array<int, 2> r = {-1, -1};
    for (unsigned i = 0; whole_registers && i < operands; i++) {
        cc::AstQualifiedType at = N(arg[i])->ty;
        if (!codegen_type_is_vector(c, at) || codegen_type_size(c, at) != bytes)
            whole_registers = false;
    }
    if (!whole_registers && (x->aux == cc::CcBuiltinX86Stencil ||
                             x->aux == cc::CcBuiltinX86Instruction))
        return codegen::virbuild_x86_stencil(e, n);
    if (!whole_registers)
        virbuild_fail(e, VIRBUILD_FAILURE(vector_operation));
    for (unsigned i = 0; i < operands; i++) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
        r[i] = virbuild_walk_value_to_register(e, &v);
    }
    int lane = 8;
    vir::Type type = wide;
    if (wide == vir::Type::Void)
        type = virbuild_vector_type(e, x->ty, &lane);
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};
    /* (an operand's lanes may be another type's: loaded as the result's) */
    virbuild_vector_binary(e, vir::Op::X86, code, type, lane, r[0], r[1], &d);
    for (auto item : common::vspan(r.data(), operands))
        virbuild_tfree(e, item);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)virbuild_laddr(e, &d));
}
VPRIV CodegenValue virbuild_bigcvt(CodegenContext *e, CodegenValue v,
                                   cc::AstQualifiedType from,
                                   cc::AstQualifiedType to)
{
    cc::Context *c = e->compile_context;
    bool fb = codegen_type_is_bitint_big(c, from),
         tb = codegen_type_is_bitint_big(c, to);
    int fk = KIND(c, from), tk = KIND(c, to);
    bool fw = fk == cc::AstTypeInt128 || fk == cc::AstTypeUint128;
    bool tw = tk == cc::AstTypeInt128 || tk == cc::AstTypeUint128;
    if (tk == cc::AstTypeVoid) {
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
        return codegen_value_constant(0);
    }
    if (codegen_type_is_float(c, from) || codegen_type_is_float(c, to))
        virbuild_fail(e, VIRBUILD_FAILURE(bit_precise_integer));
    uint32_t w[VIRBUILD_BIG_WORDS_MAX];
    unsigned src;
    bool sign = virbuild_walk_type_is_signed(c, from);
    if (fb) {
        src = virbuild_big_word_count(e, from);
        virbuild_big_words(e, v, src, w);
    } else if (fw || codegen_type_is_wide(c, from)) {
        src = 2;
        virbuild_wide_unpack(e, v, w);
    } else {
        src = 1;
        int q = virbuild_toreg(e, &v);
        if (virbuild_walk_type_size(c, from) < 8)
            virbuild_ext(e, q, virbuild_walk_type_size(c, from), sign);
        w[0] = virbuild_register_read(e, q, vir::Type::I64);
        virbuild_tfree(e, q);
    }
    if (tb) {
        unsigned dst = virbuild_big_word_count(e, to);
        uint32_t fill = virbuild_constant_integer(e, vir::Type::I64, 0);
        if (sign)
            fill = virbuild_insn_append(
                e, vir::Op::Ashr, vir::Type::I64, 0, w[src - 1],
                virbuild_constant_integer(e, vir::Type::I64, 63), 0);
        for (unsigned i = src; i < dst; i++)
            w[i] = fill;
        return virbuild_big_pack(e, to, w);
    }
    if (tw || codegen_type_is_wide(c, to))
        return virbuild_wide_pack(e, w[0], w[1]);
    int q = virbuild_treg(e);
    if (tk == cc::AstTypeBool) {
        uint32_t bits = w[0];
        for (unsigned i = 1; i < src; i++)
            bits = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, bits,
                                        w[i], 0);
        virbuild_register_write(
            e, q,
            virbuild_insn_append(
                e, vir::Op::Icmp, vir::Type::I32, 1, bits,
                virbuild_constant_integer(e, vir::Type::I64, 0), 0));
    } else {
        virbuild_register_write(e, q, w[0]);
        virbuild_ext(e, q, virbuild_walk_type_size(c, to),
                     virbuild_walk_type_is_signed(c, to));
    }
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(q));
}
/* SysV compiler-rt takes two integer pairs and returns the result in RDX:RAX. */
static CodegenValue virbuild_wide_divrem(CodegenContext *e, int op, bool sgn,
                                         const uint32_t x[2],
                                         const uint32_t y[2])
{
    int helper;
    if (op == lex::LexTokenSlash) {
        if (sgn) {
            helper = CodegenLibraryDivti3;
        } else {
            helper = CodegenLibraryUdivti3;
        }
    } else if (sgn) {
        helper = CodegenLibraryModti3;
    } else {
        helper = CodegenLibraryUmodti3;
    }
    uint32_t words[] = {x[0], x[1], y[0], y[1]};
    int selected;
    if (sgn) {
        selected = cc::AstTypeInt128;
    } else {
        selected = cc::AstTypeUint128;
    }
    cc::AstQualifiedType ty = codegen_type_primitive(selected);
    return virbuild_wide_helper_call(e, helper, ty, ty, 2, words);
}

/* a 128-bit value (its words x) shifted by the constant count, 0 to 127 */
static CodegenValue virbuild_wide_shift_constant(CodegenContext *e, bool left,
                                                 bool sgn, const uint32_t x[2],
                                                 unsigned count)
{
    uint32_t zero = virbuild_constant_integer(e, vir::Type::I64, 0);
    vir::Op right = vir::Op::Lshr;

    if (sgn)
        right = vir::Op::Ashr;
    auto shifted = [e](vir::Op op, uint32_t v, unsigned by) {
        if (!by)
            return v;
        return virbuild_insn_append(
            e, op, vir::Type::I64, 0, v,
            virbuild_constant_integer(e, vir::Type::I64, by), 0);
    };
    uint32_t lo = x[0], hi = x[1];

    if (count >= 64 && left) {
        hi = shifted(vir::Op::Shl, x[0], count - 64);
        lo = zero;
    } else if (count >= 64) {
        lo = shifted(right, x[1], count - 64);
        hi = zero;
        if (sgn)
            hi = shifted(vir::Op::Ashr, x[1], 63);
    } else if (count && left) {
        lo = shifted(vir::Op::Shl, x[0], count);
        hi = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0,
                                  shifted(vir::Op::Shl, x[1], count),
                                  shifted(vir::Op::Lshr, x[0], 64 - count), 0);
    } else if (count) {
        lo = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0,
                                  shifted(vir::Op::Lshr, x[0], count),
                                  shifted(vir::Op::Shl, x[1], 64 - count), 0);
        hi = shifted(right, x[1], count);
    }
    return virbuild_wide_pack(e, lo, hi);
}

VPRIV CodegenValue virbuild_wbin(CodegenContext *e, int op, bool sgn,
                                 CodegenValue a, CodegenValue b)
{
    std::array<uint32_t, 2> x;
    std::array<uint32_t, 2> y;
    uint32_t lo;
    uint32_t hi;
    virbuild_wide_unpack(e, a, x.data());
    if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) {
        bool left = op == lex::LexTokenLessLess;

        if (b.kind == CodegenValueConstant &&
            static_cast<uint64_t>(b.integer) < 128)
            return virbuild_wide_shift_constant(
                e, left, sgn, x.data(), static_cast<unsigned>(b.integer));
        uint32_t count = virbuild_walker_value_get(e, &b, vir::Type::I64);
        if (b.kind == CodegenValueRegister)
            virbuild_tfree(e, b.register_number);
        uint32_t zero = virbuild_constant_integer(e, vir::Type::I64, 0);
        uint32_t mask = virbuild_constant_integer(e, vir::Type::I64, 63);
        uint32_t k = virbuild_insn_append(e, vir::Op::And, vir::Type::I64, 0,
                                          count, mask, 0);
        uint32_t rev = virbuild_insn_append(
            e, vir::Op::And, vir::Type::I64, 0,
            virbuild_insn_append(e, vir::Op::Neg, vir::Type::I64, 0, k, 0, 0),
            mask, 0);
        uint32_t small = virbuild_insn_append(
            e, vir::Op::Icmp, vir::Type::I32, 6, count,
            virbuild_constant_integer(e, vir::Type::I64, 64), 0);
        uint32_t nz = virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32, 1,
                                           k, zero, 0);
        uint32_t src;
        if (left) {
            src = x[0];
        } else {
            src = x[1];
        }
        vir::Op shift;
        if (left) {
            shift = vir::Op::Shl;
        } else if (sgn) {
            shift = vir::Op::Ashr;
        } else {
            shift = vir::Op::Lshr;
        }
        uint32_t outer =
            virbuild_insn_append(e, shift, vir::Type::I64, 0, src, k, 0);
        vir::Op selected;
        if (left) {
            selected = vir::Op::Lshr;
        } else {
            selected = vir::Op::Shl;
        }
        uint32_t cross =
            virbuild_insn_append(e, selected, vir::Type::I64, 0, src, rev, 0);
        cross = virbuild_insn_append(e, vir::Op::Select, vir::Type::I64, 0, nz,
                                     cross, zero);
        vir::Op selected_2;
        if (left) {
            selected_2 = vir::Op::Shl;
        } else {
            selected_2 = vir::Op::Lshr;
        }
        uint32_t selected_3;
        if (left) {
            selected_3 = x[1];
        } else {
            selected_3 = x[0];
        }
        uint32_t inner = virbuild_insn_append(e, selected_2, vir::Type::I64, 0,
                                              selected_3, k, 0);
        inner = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, inner,
                                     cross, 0);
        inner = virbuild_insn_append(e, vir::Op::Select, vir::Type::I64, 0,
                                     small, inner, outer);
        uint32_t fill;
        if (!left && sgn) {
            fill = virbuild_insn_append(e, vir::Op::Ashr, vir::Type::I64, 0,
                                        src, mask, 0);
        } else {
            fill = zero;
        }
        outer = virbuild_insn_append(e, vir::Op::Select, vir::Type::I64, 0,
                                     small, outer, fill);
        uint32_t selected_4;
        if (left) {
            selected_4 = outer;
        } else {
            selected_4 = inner;
        }
        uint32_t selected_5;
        if (left) {
            selected_5 = inner;
        } else {
            selected_5 = outer;
        }
        return virbuild_wide_pack(e, selected_4, selected_5);
    }
    virbuild_wide_unpack(e, b, y.data());
    if (op == lex::LexTokenSlash || op == lex::LexTokenPercent)
        return virbuild_wide_divrem(e, op, sgn, x.data(), y.data());
    if (op == lex::LexTokenStar) {
        /* Modulo 2^128, only the low product and the two cross terms survive. */
        lo = virbuild_insn_append(e, vir::Op::Mul, vir::Type::I64, 0, x[0],
                                  y[0], 0);
        hi = virbuild_insn_append(e, vir::Op::Umulhi, vir::Type::I64, 0, x[0],
                                  y[0], 0);
        uint32_t cross0 = virbuild_insn_append(e, vir::Op::Mul, vir::Type::I64,
                                               0, x[0], y[1], 0);
        uint32_t cross1 = virbuild_insn_append(e, vir::Op::Mul, vir::Type::I64,
                                               0, x[1], y[0], 0);
        hi = virbuild_insn_append(e, vir::Op::Add, vir::Type::I64, 0, hi,
                                  cross0, 0);
        hi = virbuild_insn_append(e, vir::Op::Add, vir::Type::I64, 0, hi,
                                  cross1, 0);
        return virbuild_wide_pack(e, lo, hi);
    }
    vir::Op opcode;
    switch (op) {
    case lex::LexTokenAmpersand:
        opcode = vir::Op::And;
        break;
    case lex::LexTokenPipe:
        opcode = vir::Op::Or;
        break;
    case lex::LexTokenCaret:
        opcode = vir::Op::Xor;
        break;
    case lex::LexTokenPlus:
        opcode = vir::Op::Add;
        break;
    case lex::LexTokenMinus:
        opcode = vir::Op::Sub;
        break;
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(wide_integer));
    }
    lo = virbuild_insn_append(e, opcode, vir::Type::I64, 0, x[0], y[0], 0);
    hi = virbuild_insn_append(e, opcode, vir::Type::I64, 0, x[1], y[1], 0);
    if (opcode == vir::Op::Add || opcode == vir::Op::Sub) {
        uint32_t selected_6;
        if (opcode == vir::Op::Add) {
            selected_6 = lo;
        } else {
            selected_6 = x[0];
        }
        uint32_t selected_7;
        if (opcode == vir::Op::Add) {
            selected_7 = x[0];
        } else {
            selected_7 = y[0];
        }
        uint32_t carry = virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                              6, selected_6, selected_7, 0);
        hi = virbuild_insn_append(
            e, opcode, vir::Type::I64, 0, hi,
            virbuild_value_convert(e, carry, vir::Type::I64), 0);
    }
    return virbuild_wide_pack(e, lo, hi);
}

VPRIV CodegenValue virbuild_wun(CodegenContext *e, int op, CodegenValue a)
{
    if (op == lex::LexTokenMinus)
        return virbuild_wbin(e, lex::LexTokenMinus, false,
                             codegen_value_constant(0), a);
    if (op == lex::LexTokenTilde)
        return virbuild_wbin(e, lex::LexTokenCaret, false, a,
                             codegen_value_constant(-1));
    virbuild_fail(e, VIRBUILD_FAILURE(wide_integer));
}
VPRIV CodegenValue virbuild_wcmp(CodegenContext *e, int op, bool sgn,
                                 CodegenValue a, CodegenValue b)
{
    std::array<uint32_t, 2> x;
    std::array<uint32_t, 2> y;
    /* A switch reuses its selector after every comparison. */
    int q = virbuild_treg(e);
    virbuild_wide_unpack(e, a, x.data());
    virbuild_wide_unpack(e, b, y.data());
    uint32_t lo = virbuild_insn_append(
        e, vir::Op::Icmp, vir::Type::I32,
        virbuild_integer_condition_code(op, false), x[0], y[0], 0);
    uint32_t eq = virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32, 0,
                                       x[1], y[1], 0);
    uint32_t hi = virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                       virbuild_integer_condition_code(op, sgn),
                                       x[1], y[1], 0);
    virbuild_register_write(e, q,
                            virbuild_insn_append(e, vir::Op::Select,
                                                 vir::Type::I32, 0, eq, lo,
                                                 hi));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(q));
}

static CodegenValue virbuild_wide_float_convert(CodegenContext *e,
                                                CodegenValue v,
                                                cc::AstQualifiedType from,
                                                cc::AstQualifiedType to,
                                                bool to_wide)
{
    cc::Context *c = e->compile_context;
    bool single = KIND(c, to_wide ? from : to) == cc::AstTypeFloat;
    bool sign = KIND(c, to_wide ? to : from) == cc::AstTypeInt128;
    int helper;
    if (to_wide) {
        if (sign) {
            if (single) {
                helper = CodegenLibraryFixsfti;
            } else {
                helper = CodegenLibraryFixdfti;
            }
        } else if (single) {
            helper = CodegenLibraryFixunssfti;
        } else {
            helper = CodegenLibraryFixunsdfti;
        }
    } else {
        if (sign) {
            if (single) {
                helper = CodegenLibraryFloattisf;
            } else {
                helper = CodegenLibraryFloattidf;
            }
        } else if (single) {
            helper = CodegenLibraryFloatuntisf;
        } else {
            helper = CodegenLibraryFloatuntidf;
        }
    }

    uint32_t words[2];
    if (to_wide) {
        vir::Type selected;
        if (single) {
            selected = vir::Type::F32;
        } else {
            selected = vir::Type::F64;
        }
        words[0] = virbuild_walker_value_get(e, &v, selected);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
    } else {
        virbuild_wide_unpack(e, v, words);
    }
    return virbuild_wide_helper_call(e, helper, to, from, 1, words);
}

VPRIV CodegenValue virbuild_wcvt(CodegenContext *e, CodegenValue v,
                                 cc::AstQualifiedType from,
                                 cc::AstQualifiedType to)
{
    cc::Context *c = e->compile_context;
    bool fw = KIND(c, from) == cc::AstTypeInt128 ||
              KIND(c, from) == cc::AstTypeUint128;
    bool tw =
        KIND(c, to) == cc::AstTypeInt128 || KIND(c, to) == cc::AstTypeUint128;
    if (fw && tw)
        return v;
    if ((fw && (KIND(c, to) == cc::AstTypeFloat ||
                KIND(c, to) == cc::AstTypeDouble)) ||
        (tw && (KIND(c, from) == cc::AstTypeFloat ||
                KIND(c, from) == cc::AstTypeDouble)))
        return virbuild_wide_float_convert(e, v, from, to, tw);
    int other = KIND(c, from);
    if (fw)
        other = KIND(c, to);
    if ((fw || tw) && other == cc::AstTypeLongDouble && CODEGEN_IS_X64(c))
        return codegen::virbuild_soft_cvt(e, v, from, to); /* (x87) */
    if ((fw || tw) && (other == cc::AstTypeFloat128 ||
                       (other == cc::AstTypeLongDouble && !CODEGEN_IS_X64(c))))
        return codegen::virbuild_quad_wide_convert(e, v, from, to);
    if (codegen_type_is_float(c, from) || codegen_type_is_float(c, to) ||
        (!fw && !tw))
        virbuild_fail(e, VIRBUILD_FAILURE(wide_integer));
    if (tw) {
        int q = virbuild_toreg(e, &v);
        bool sign = virbuild_walk_type_is_signed(c, from);
        if (virbuild_walk_type_size(c, from) < 8)
            virbuild_ext(e, q, virbuild_walk_type_size(c, from), sign);
        uint32_t lo = virbuild_register_read(e, q, vir::Type::I64);
        uint32_t hi;
        if (sign) {
            hi = virbuild_insn_append(
                e, vir::Op::Ashr, vir::Type::I64, 0, lo,
                virbuild_constant_integer(e, vir::Type::I64, 63), 0);
        } else {
            hi = virbuild_constant_integer(e, vir::Type::I64, 0);
        }
        virbuild_tfree(e, q);
        return virbuild_wide_pack(e, lo, hi);
    }
    uint32_t w[2];
    virbuild_wide_unpack(e, v, w);
    int q = virbuild_treg(e);
    if (KIND(c, to) == cc::AstTypeBool) {
        uint32_t bits = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0,
                                             w[0], w[1], 0);
        virbuild_register_write(
            e, q,
            virbuild_insn_append(
                e, vir::Op::Icmp, vir::Type::I32, 1, bits,
                virbuild_constant_integer(e, vir::Type::I64, 0), 0));
    } else {
        virbuild_register_write(e, q, w[0]);
        virbuild_ext(e, q, virbuild_walk_type_size(c, to),
                     virbuild_walk_type_is_signed(c, to));
    }
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(q));
}

/* ---------------- floating point ---------------- */

VPRIV vir::Type virbuild_float_type(CodegenContext *e, cc::AstQualifiedType t)
{
    int k = KIND(e->compile_context, t);

    if (k == cc::AstTypeFloat)
        return vir::Type::F32;
    if (k == cc::AstTypeDouble ||
        (k == cc::AstTypeLongDouble &&
         codegen_type_size(e->compile_context, t) == 8))
        return vir::Type::F64;
    virbuild_fail(e, VIRBUILD_FAILURE(unsupported_floating_type));
}

static int virbuild_float_result_register(CodegenContext *e,
                                          const CodegenValue *a,
                                          const CodegenValue *b)
{
    int r;
    if (a->kind == CodegenValueRegister &&
        a->register_number >= VIRBUILD_FLOAT_REGISTER_FIRST) {
        r = static_cast<int>(a->register_number);
    } else {
        r = virbuild_ftreg(e);
    }

    if (b && b->kind == CodegenValueRegister && b->register_number != r)
        virbuild_tfree(e, b->register_number);
    return r;
}

VPRIV CodegenValue virbuild_fconst(CodegenContext *e, uint64_t bits, int size)
{
    if (size == 2)
        return codegen::virbuild_soft_fconst(e, bits);
    int r = virbuild_ftreg(e);

    uint32_t selected;
    if (size == 4) {
        selected = 0;
    } else {
        selected = static_cast<uint32_t>(bits >> 32);
    }
    vir::Type selected_2;
    if (size == 4) {
        selected_2 = vir::Type::F32;
    } else {
        selected_2 = vir::Type::F64;
    }
    virbuild_register_write(
        e, r,
        virbuild_constant_make(e, vir::Op::Fconst, selected_2, 0,
                               static_cast<uint32_t>(bits), selected));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

/* a is the product an expression just made (in its name still), or that negated: the fmul, else 0.
 * *fl: VIR_INSN_FLAG_NEGP when negated. */
static uint32_t virbuild_float_product(CodegenContext *e, const CodegenValue *a,
                                       uint32_t x, vir::Type ty, uint32_t *fl)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t m = x;

    *fl = 0;
    /* (arm64 only: the one lowering with fmadd) */
    if (e->compile_context->o->no_fp_contract ||
        e->compile_context->o->target > pp::PpDarwin ||
        a->kind != CodegenValueRegister ||
        a->register_number < VIRBUILD_FLOAT_REGISTER_FIRST ||
        V->float_products[a->register_number - VIRBUILD_FLOAT_REGISTER_FIRST] !=
            x ||
        !x)
        return 0;
    if (V->insns[m].insn.op == vir::Op::Fneg)
        *fl |= vir::VirInsnFlagNegp, m = V->insns[m].insn.a;
    if (V->insns[m].insn.op != vir::Op::Fmul || V->insns[m].insn.type != ty)
        return 0;
    if (V->insns[V->insns[m].insn.a].insn.op == vir::Op::Fconst &&
        V->insns[V->insns[m].insn.b].insn.op == vir::Op::Fconst)
        return 0; /* (a constant product is rounded on its own) */
    return m;
}

VPRIV CodegenValue virbuild_fbin(CodegenContext *e, int op,
                                 cc::AstQualifiedType t, CodegenValue a,
                                 CodegenValue b)
{
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fbin(e, op, t, a, b);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty),
             y = virbuild_walker_value_get(e, &b, ty);
    int r = virbuild_float_result_register(e, &a, &b);
    vir::Op vop;
    if (op == lex::LexTokenPlus) {
        vop = vir::Op::Fadd;
    } else if (op == lex::LexTokenMinus) {
        vop = vir::Op::Fsub;
    } else if (op == lex::LexTokenStar) {
        vop = vir::Op::Fmul;
    } else {
        vop = vir::Op::Fdiv;
    }
    uint32_t v, m = 0, fl = 0;
    bool left = true;

    if (vop <= vir::Op::Fsub &&
        !(m = virbuild_float_product(e, &a, x, ty, &fl)))
        left = false, m = virbuild_float_product(e, &b, y, ty, &fl);
    if (m) {
        /* a product this expression made, added or subtracted: one fused operation, as clang's
		 * -ffp-contract=on (the left operand first; the product itself goes when nothing else reads it) */
        const VirbuildPreirInsn *P = e->vir_builder->insns;
        uint32_t pa = P[m].insn.a, pb = P[m].insn.b, c = x;
        if (left)
            c = y;

        if (vop == vir::Op::Fsub) {
            if (left) {
                fl ^= vir::VirInsnFlagNegc;
            } else {
                fl ^= vir::VirInsnFlagNegp;
            }
        }
        /* a negated factor or addend is a flag (exact) */
        if (P[pa].insn.op == vir::Op::Fneg)
            fl ^= vir::VirInsnFlagNegp, pa = P[pa].insn.a;
        if (P[pb].insn.op == vir::Op::Fneg)
            fl ^= vir::VirInsnFlagNegp, pb = P[pb].insn.a;
        if (P[c].insn.op == vir::Op::Fneg)
            fl ^= vir::VirInsnFlagNegc, c = P[c].insn.a;
        v = virbuild_insn_append(e, vir::Op::Fma, ty, fl, pa, pb, c);
    } else {
        v = virbuild_insn_append(e, vop, ty, 0, x, y, 0);
    }
    virbuild_register_write(e, r, v);
    if (vop == vir::Op::Fmul)
        e->vir_builder->float_products[r - VIRBUILD_FLOAT_REGISTER_FIRST] = v;
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_fabs(CodegenContext *e, cc::AstQualifiedType t,
                                 CodegenValue a)
{
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fneg(e, t, a, true);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_float_result_register(e, &a, nullptr);

    virbuild_register_write(
        e, r, virbuild_insn_append(e, vir::Op::Fabs, ty, 0, x, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_fneg(CodegenContext *e, cc::AstQualifiedType t,
                                 CodegenValue a)
{
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fneg(e, t, a, false);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_float_result_register(e, &a, nullptr);

    bool prod =
        a.kind == CodegenValueRegister &&
        a.register_number >= VIRBUILD_FLOAT_REGISTER_FIRST && x &&
        e->vir_builder->float_products[a.register_number -
                                       VIRBUILD_FLOAT_REGISTER_FIRST] == x &&
        e->vir_builder->insns[x].insn.op == vir::Op::Fmul;
    uint32_t v = virbuild_insn_append(e, vir::Op::Fneg, ty, 0, x, 0, 0);

    virbuild_register_write(e, r, v);
    if (prod)
        e->vir_builder->float_products[r - VIRBUILD_FLOAT_REGISTER_FIRST] = v;
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_fsqrt(CodegenContext *e, cc::AstQualifiedType t,
                                  CodegenValue a)
{
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fsqrt(e, t, a);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_float_result_register(e, &a, nullptr);

    virbuild_register_write(
        e, r, virbuild_insn_append(e, vir::Op::Fsqrt, ty, 0, x, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

/* pow(x, 0.25) under -ffast-math: sqrt(sqrt(x)), a double */
VPRIV CodegenValue virbuild_root4(CodegenContext *e, CodegenValue a)
{
    uint32_t x = virbuild_walker_value_get(e, &a, vir::Type::F64);
    int r = virbuild_float_result_register(e, &a, nullptr);

    x = virbuild_insn_append(e, vir::Op::Fsqrt, vir::Type::F64, 0, x, 0, 0);
    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Fsqrt, vir::Type::F64, 0, x, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
/* crc32 (crc32c64 of 1, 2, 4 or 8 bytes) and pblendvb (a byte's sign as a
   mask: pcmpgtb against zero, then vbitsel); SSE4.2's string comparisons
   are asm bodies of the front end (x86_pcmpstr_body_build) */
VPRIV CodegenValue virbuild_pcmpstr(CodegenContext *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);
    const uint32_t *arg = &c->lists[x->b];
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    X86Features features = cc::x86_features_get(c, fn);

    if (x->aux == cc::CcBuiltinX86Crc32 &&
        x86_feature_has(features, X86_FEATURE_CRC32)) {
        int size = virbuild_walk_type_size(c, N(arg[1])->ty);
        CodegenValue crc = virbuild_walk_value_emit(e, arg[0]);
        uint32_t seed = virbuild_walker_value_get(e, &crc, vir::Type::I64);
        if (crc.kind == CodegenValueRegister)
            virbuild_tfree(e, crc.register_number);
        CodegenValue data = virbuild_walk_value_emit(e, arg[1]);
        uint32_t bytes = virbuild_walker_value_get(e, &data, vir::Type::I64);
        if (data.kind == CodegenValueRegister)
            virbuild_tfree(e, data.register_number);
        int r = virbuild_treg(e);
        virbuild_register_write(
            e, r,
            virbuild_insn_append(
                e, vir::Op::Crc32c64, vir::Type::I64,
                static_cast<uint32_t>(std::countr_zero(
                    static_cast<unsigned>(static_cast<unsigned>(size)))),
                seed, bytes, 0));
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = static_cast<uint8_t>(r));
    }
    uint32_t greater;
    if (x->aux == cc::CcBuiltinX86Blendvb &&
        x86_feature_has(features, X86_FEATURE_SSE41) &&
        codegen::x64_x86_operator_code("pcmpgtb", &greater)) {
        std::array<int, 3> r;
        uint32_t v[3];
        for (int i = 0; i < 3; i++) {
            CodegenValue value = virbuild_walk_value_emit(e, arg[i]);
            r[static_cast<size_t>(i)] =
                virbuild_walk_value_to_register(e, &value);
        }
        for (int i = 0; i < 3; i++) {
            v[static_cast<size_t>(i)] = virbuild_vector_load(
                e, vir::Type::I64x2, 8, r[static_cast<size_t>(i)], 0);
            virbuild_tfree(e, r[static_cast<size_t>(i)]);
        }
        uint32_t zero = virbuild_insn_append(
            e, vir::Op::Vsplat, vir::Type::I64x2, 0,
            virbuild_constant_integer(e, vir::Type::I64, 0), 0, 0);
        uint32_t mask = virbuild_insn_append(e, vir::Op::X86, vir::Type::I64x2,
                                             0, zero, v[2], greater);
        uint32_t blended = virbuild_insn_append(
            e, vir::Op::Vbitsel, vir::Type::I64x2, 0, mask, v[1], v[0]);
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset = virbuild_walk_slot_temporary(e, 16, 16)};
        virbuild_vector_store(e, blended, vir::Type::I64x2, &d);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number =
                               static_cast<uint8_t>(virbuild_laddr(e, &d)));
    }
    virbuild_fail(e, VIRBUILD_FAILURE(string_compare));
}

VPRIV CodegenValue virbuild_fcmp(CodegenContext *e, int op,
                                 cc::AstQualifiedType t, CodegenValue a,
                                 CodegenValue b)
{
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fcmp(e, op, t, a, b);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty),
             y = virbuild_walker_value_get(e, &b, ty), cc;
    int r;

    switch (op) {
    case lex::LexTokenEqualEqual:
        cc = 0;
        break;
    case lex::LexTokenExclamationEqual:
        cc = 1;
        break;
    case lex::LexTokenLess:
        cc = 2;
        break;
    case lex::LexTokenLessEqual:
        cc = 3;
        break;
    case lex::LexTokenGreater:
        cc = 4;
        break;
    case lex::LexTokenGreaterEqual:
        cc = 5;
        break;
    case WalkFloatCompareUnordered:
        cc = 6;
        break;
    case WalkFloatCompareOrderedNotEqual:
        cc = 7;
        break;
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_float_comparison));
    }
    if (a.kind == CodegenValueRegister)
        virbuild_tfree(e, a.register_number);
    if (b.kind == CodegenValueRegister)
        virbuild_tfree(e, b.register_number);
    r = virbuild_treg(e);
    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Fcmp, vir::Type::I32, cc, x, y, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

VPRIV CodegenValue virbuild_cvt(CodegenContext *e, CodegenValue v,
                                cc::AstQualifiedType from,
                                cc::AstQualifiedType to)
{
    if (codegen::virbuild_type_is_soft_float(e, from) ||
        codegen::virbuild_type_is_soft_float(e, to))
        return codegen::virbuild_soft_cvt(e, v, from, to);
    cc::Context *c = e->compile_context;
    bool ff = codegen_type_is_float(c, from), tf = codegen_type_is_float(c, to);
    int fs = virbuild_walk_type_size(c, from),
        ts = virbuild_walk_type_size(c, to);
    uint32_t x;
    int r;

    if (ff && tf) {
        vir::Type a = virbuild_float_type(e, from),
                  b = virbuild_float_type(e, to);

        x = virbuild_walker_value_get(e, &v, a);
        if (a != b)
            x = virbuild_insn_append(
                e, a == vir::Type::F32 ? vir::Op::Fext : vir::Op::Ftrunc, b, 0,
                x, 0, 0);
        r = virbuild_float_result_register(e, &v, nullptr);
        virbuild_register_write(e, r, x);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)r);
    }
    if (tf) { /* integer to float */
        bool sg = virbuild_walk_type_is_signed(c, from);
        vir::Type b = virbuild_float_type(e, to),
                  it = fs == 8 ? vir::Type::I64 : vir::Type::I32;

        vir::Type selected;
        if (fs == 8) {
            selected = vir::Type::I64;
        } else if ((fs < 4 || sg)) {
            selected = vir::Type::I64;
        } else {
            selected = vir::Type::I32;
        }
        x = virbuild_walker_value_get(e, &v, selected);
        if (fs < 8 && sg) { /* the low fs bytes, signed: as i32 */
            x = virbuild_insn_append(
                e, vir::Op::Ext, vir::Type::I64,
                virbuild_integer_log2(static_cast<uint64_t>(fs)) |
                    vir::VirInsnFlagMs,
                x, 0, 0);
            x = virbuild_value_convert(e, x, vir::Type::I32);
            it = vir::Type::I32;
        } else if (fs < 4) {
            x = virbuild_value_convert(
                e,
                virbuild_insn_append(
                    e, vir::Op::Ext, vir::Type::I64,
                    virbuild_integer_log2(static_cast<uint64_t>(fs)), x, 0, 0),
                vir::Type::I32);
            it = vir::Type::I32;
        }
        (void)it;
        if (v.kind == CodegenValueRegister &&
            v.register_number < VIRBUILD_FLOAT_REGISTER_FIRST)
            virbuild_tfree(e, v.register_number);
        r = virbuild_ftreg(e);
        vir::Op selected_2;
        if (sg) {
            selected_2 = vir::Op::S2f;
        } else {
            selected_2 = vir::Op::U2f;
        }
        if (!sg && fs == 8) {
            /* a 64-bit unsigned number: signed conversion, but from half of
               it (the low bit kept, to round right) and doubled, when the top
               bit is set */
            uint32_t one = virbuild_constant_integer(e, vir::Type::I64, 1);
            uint32_t top = virbuild_insn_append(
                e, vir::Op::Icmp, vir::Type::I32,
                virbuild_integer_condition_code(lex::LexTokenLess, true), x,
                virbuild_constant_integer(e, vir::Type::I64, 0), 0);
            uint32_t half = virbuild_insn_append(
                e, vir::Op::Or, vir::Type::I64, 0,
                virbuild_insn_append(e, vir::Op::Lshr, vir::Type::I64, 0, x,
                                     one, 0),
                virbuild_insn_append(e, vir::Op::And, vir::Type::I64, 0, x, one,
                                     0),
                0);
            uint32_t from_half =
                virbuild_insn_append(e, vir::Op::S2f, b, 0, half, 0, 0);
            uint32_t doubled = virbuild_insn_append(e, vir::Op::Fadd, b, 0,
                                                    from_half, from_half, 0);
            uint32_t direct =
                virbuild_insn_append(e, vir::Op::S2f, b, 0, x, 0, 0);

            virbuild_register_write(e, r,
                                    virbuild_insn_append(e, vir::Op::Select, b,
                                                         0, top, doubled,
                                                         direct));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number = static_cast<uint8_t>(r));
        }
        virbuild_register_write(
            e, r, virbuild_insn_append(e, selected_2, b, 0, x, 0, 0));
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)r);
    }
    if (KIND(c, to) == cc::AstTypeBool) {
        vir::Type a = virbuild_float_type(e, from);

        x = virbuild_walker_value_get(e, &v, a);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
        r = virbuild_treg(e);
        virbuild_register_write(
            e, r,
            virbuild_insn_append(
                e, vir::Op::Fcmp, vir::Type::I32, 1, x,
                virbuild_constant_make(e, vir::Op::Fconst, a, 0, 0, 0), 0));
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)r);
    }
    { /* float to integer */
        vir::Type a = virbuild_float_type(e, from),
                  it = ts == 8 ? vir::Type::I64 : vir::Type::I32;
        bool sg = virbuild_walk_type_is_signed(c, to);

        x = virbuild_walker_value_get(e, &v, a);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
        r = virbuild_treg(e);
        vir::Op selected_3;
        if (sg) {
            selected_3 = vir::Op::F2s;
        } else {
            selected_3 = vir::Op::F2u;
        }
        if (CODEGEN_IS_X64(c) && !sg && it == vir::Type::I64) {
            uint64_t limit_bits = 0x43e0000000000000ull; /* 2^63 as double */
            if (a == vir::Type::F32)
                limit_bits = 0x5f000000ull; /* 2^63 as float */
            uint32_t limit = virbuild_constant_make(
                e, vir::Op::Fconst, a, 0, static_cast<uint32_t>(limit_bits),
                static_cast<uint32_t>(limit_bits >> 32));
            uint32_t small = virbuild_insn_append(
                e, vir::Op::Fcmp, vir::Type::I32, 2, x, limit, 0);
            uint32_t lo = virbuild_insn_append(e, vir::Op::F2s, it, 0, x, 0, 0);
            uint32_t shifted =
                virbuild_insn_append(e, vir::Op::Fsub, a, 0, x, limit, 0);
            uint32_t hi = virbuild_insn_append(
                e, vir::Op::Xor, it, 0,
                virbuild_insn_append(e, vir::Op::F2s, it, 0, shifted, 0, 0),
                virbuild_constant_integer(e, it,
                                          static_cast<int64_t>(1ull << 63)),
                0);
            x = virbuild_insn_append(e, vir::Op::Select, it, 0, small, lo, hi);
        } else {
            x = virbuild_insn_append(e, selected_3, it, 0, x, 0, 0);
        }
        virbuild_register_write(e, r, x);
        if (ts < 4)
            virbuild_ext(e, r, ts, sg);
        else if (ts == 4 && sg)
            virbuild_ext(e, r, 4, true);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)r);
    }
}

VPRIV CodegenValue virbuild_fbits(CodegenContext *e, CodegenValue v, int size)
{
    vir::Type selected;
    if (size == 2) { /* a half: its bits already (SPEC-vir.md 7.6) */
        uint32_t bits = virbuild_walker_value_get(e, &v, vir::Type::I32);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
        int q = virbuild_treg(e);
        virbuild_register_write(e, q, bits);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = static_cast<uint8_t>(q));
    }
    if (size == 4) {
        selected = vir::Type::F32;
    } else {
        selected = vir::Type::F64;
    }
    uint32_t x = virbuild_walker_value_get(e, &v, selected);
    int r;

    if (v.kind == CodegenValueRegister)
        virbuild_tfree(e, v.register_number);
    r = virbuild_treg(e);
    vir::Type selected_2;
    if (size == 4) {
        selected_2 = vir::Type::I32;
    } else {
        selected_2 = vir::Type::I64;
    }
    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Bitcast, selected_2, 0, x, 0, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
