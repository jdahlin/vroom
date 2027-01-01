/* The walker's lowering interface for values: conversions, registers, integer and floating point operations. */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;
import :walk;
import :builder;
import :x64;

extern "C++" {

namespace codegen
{

/* ---------------- conversions ---------------- */

uint32_t virbuild_value_convert_in_block(CodegenContext *e, uint32_t b,
                                         uint32_t v, vir::Type to)
{
    VirbuildContext *context = e->vir_builder;
    vir::Type from = context->f.insns[v].type;

    if (from == to)
        return v;
    if (context->f.insns[v].op == vir::Op::Iconst && to != vir::Type::F32 &&
        to != vir::Type::F64) {
        uint64_t x = context->f.insns[v].b |
                     static_cast<uint64_t>(context->f.insns[v].c) << 32;

        int64_t selected = 0;
        if (to == vir::Type::I32) {
            selected = static_cast<int64_t>(static_cast<uint32_t>(x));
        } else {
            selected = static_cast<int64_t>(x);
        }
        return virbuild_constant_integer(e, to, selected);
    }
    switch (vir::type_pair(from, to)) {
    case vir::type_pair(vir::Type::I32, vir::Type::I64):
        return virbuild_block_insn_append(e, b, vir::Op::Ext, vir::Type::I64, 2,
                                          v, 0, 0);
    case vir::type_pair(vir::Type::I64, vir::Type::I32):
        return virbuild_block_insn_append(e, b, vir::Op::Trunc, vir::Type::I32,
                                          0, v, 0, 0);
    case vir::type_pair(vir::Type::Ptr, vir::Type::I64):
        return virbuild_block_insn_append(e, b, vir::Op::P2i, vir::Type::I64, 0,
                                          v, 0, 0);
    case vir::type_pair(vir::Type::I64, vir::Type::Ptr):
        return virbuild_block_insn_append(e, b, vir::Op::I2p, vir::Type::Ptr, 0,
                                          v, 0, 0);
    case vir::type_pair(vir::Type::I32, vir::Type::Ptr):
        return virbuild_block_insn_append(
            e, b, vir::Op::I2p, vir::Type::Ptr, 0,
            virbuild_block_insn_append(e, b, vir::Op::Ext, vir::Type::I64, 2, v,
                                       0, 0),
            0, 0);
    case vir::type_pair(vir::Type::Ptr, vir::Type::I32):
        return virbuild_block_insn_append(
            e, b, vir::Op::Trunc, vir::Type::I32, 0,
            virbuild_block_insn_append(e, b, vir::Op::P2i, vir::Type::I64, 0, v,
                                       0, 0),
            0, 0);
    case vir::type_pair(vir::Type::I32, vir::Type::F32):
    case vir::type_pair(vir::Type::I64, vir::Type::F64):
    case vir::type_pair(vir::Type::F32, vir::Type::I32):
    case vir::type_pair(vir::Type::F64, vir::Type::I64):
        return virbuild_block_insn_append(e, b, vir::Op::Bitcast, to, 0, v, 0,
                                          0);
    case vir::type_pair(vir::Type::Ptr,
                        vir::Type::F64): /* (a pointer in a 64-bit vector) */
        return virbuild_block_insn_append(
            e, b, vir::Op::Bitcast, vir::Type::F64, 0,
            virbuild_block_insn_append(e, b, vir::Op::P2i, vir::Type::I64, 0, v,
                                       0, 0),
            0, 0);
    case vir::type_pair(vir::Type::F64, vir::Type::Ptr):
        return virbuild_block_insn_append(
            e, b, vir::Op::I2p, vir::Type::Ptr, 0,
            virbuild_block_insn_append(e, b, vir::Op::Bitcast, vir::Type::I64,
                                       0, v, 0, 0),
            0, 0);
    case vir::type_pair(vir::Type::I64, vir::Type::F32):
        return virbuild_block_insn_append(
            e, b, vir::Op::Bitcast, vir::Type::F32, 0,
            virbuild_block_insn_append(e, b, vir::Op::Trunc, vir::Type::I32, 0,
                                       v, 0, 0),
            0, 0);
    case vir::type_pair(vir::Type::F32, vir::Type::I64):
        return virbuild_block_insn_append(
            e, b, vir::Op::Ext, vir::Type::I64, 2,
            virbuild_block_insn_append(e, b, vir::Op::Bitcast, vir::Type::I32,
                                       0, v, 0, 0),
            0, 0);
    default:
        break;
    }
    snprintf(context->failure_detail, sizeof context->failure_detail,
             "type %u read as %u", static_cast<unsigned>(from),
             static_cast<unsigned>(to));
    virbuild_fail(e, virbuild_failure(VirbuildFailureValueTypeMismatch));
}

uint32_t virbuild_value_convert(CodegenContext *e, uint32_t v, vir::Type to)
{
    return virbuild_value_convert_in_block(e, e->vir_builder->current_block, v,
                                           to);
}

/* name r's value as type ty */
uint32_t virbuild_register_read(CodegenContext *e, int r, vir::Type ty)
{
    if (r < 0 || r >= VIRBUILD_REGISTER_NONE)
        virbuild_fail(e, virbuild_failure(VirbuildFailureNoSuchRegister));
    return virbuild_value_convert(
        e,
        virbuild_variable_read(e, static_cast<uint32_t>(r),
                               e->vir_builder->current_block, ty),
        ty);
}

uint32_t virbuild_register_read_raw(CodegenContext *e,
                                    int r) /* name r's value as it is */
{
    VirbuildContext *context = e->vir_builder;
    uint32_t *d = virbuild_variable_find(e, context->current_block,
                                         static_cast<uint32_t>(r));

    if (d)
        return *d;
    vir::Type selected = context->register_types[r];
    if (selected != vir::Type::Void) {
        /* (written in an earlier block, an inlined call's: its type) */
    } else if (r >= VIRBUILD_FLOAT_REGISTER_FIRST) {
        selected = vir::Type::F64;
    } else {
        selected = vir::Type::I64;
    }
    return virbuild_variable_read(e, static_cast<uint32_t>(r),
                                  context->current_block, selected);
}

void virbuild_register_write(CodegenContext *e, int r, uint32_t v)
{
    if (r < 0 || r >= VIRBUILD_REGISTER_NONE)
        virbuild_fail(e, virbuild_failure(VirbuildFailureNoSuchRegister));
    if (r >= VIRBUILD_FLOAT_REGISTER_FIRST)
        e->vir_builder->float_products[r - VIRBUILD_FLOAT_REGISTER_FIRST] = 0;
    e->vir_builder->register_types[r] = virbuild_value_type(e, v);
    virbuild_variable_write(e, static_cast<uint32_t>(r),
                            e->vir_builder->current_block, v);
}

vir::Type virbuild_integer_type(int size)
{
    if (size == 8) {
        return vir::Type::I64;
    }
    return vir::Type::I32;
}

/* byte `offset` of a symbol as one constant, also where the code reaches the symbol through the GOT */
uint32_t virbuild_symbol_constant(CodegenContext *e, uint32_t reference,
                                  int64_t offset)
{
    const auto bits = static_cast<uint64_t>(offset);

    codegen_reference_note(e, reference);
    return virbuild_constant_make(e, vir::Op::Symaddr, vir::Type::Ptr,
                                  reference, static_cast<uint32_t>(bits),
                                  static_cast<uint32_t>(bits >> 32));
}

/* byte `offset` of a symbol: one address where the code reaches the symbol itself.  Through the GOT it is a sum,
   for each offset would load the symbol's address again */
uint32_t virbuild_symbol_address(CodegenContext *e, uint32_t reference,
                                 int64_t offset)
{
    const bool is_sum = offset && e->unit->options->opt &&
                        reference_kind(reference) == CodegenReferenceSymbol &&
                        codegen_symbol_needs_got(e->compile_context, reference);
    if (!is_sum)
        return virbuild_symbol_constant(e, reference, offset);
    return virbuild_insn_append(
        e, vir::Op::Ptradd, vir::Type::Ptr, 0,
        virbuild_symbol_constant(e, reference, 0),
        virbuild_constant_integer(e, vir::Type::I64, offset), 0);
}

/* a walker value as a VIR value of type ty */
uint32_t virbuild_walker_value_get(CodegenContext *e, const CodegenValue *v,
                                   vir::Type ty)
{
    switch (v->kind) {
    case CodegenValueConstant:
        if (ty == vir::Type::F32 || ty == vir::Type::F64)
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureIntegerConstantAsFloat));
        return virbuild_constant_integer(e, ty,
                                         static_cast<int64_t>(v->integer));
    case CodegenValueAddress: {
        uint32_t a = virbuild_symbol_address(e, v->reference,
                                             static_cast<int64_t>(v->integer));

        return virbuild_value_convert(e, a, ty);
    }
    case CodegenValueRegister:
        return virbuild_register_read(e, v->register_number, ty);
    default:
        virbuild_fail(e, virbuild_failure(VirbuildFailureUnsupportedValueKind));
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

int virbuild_treg(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    for (int w = 0; w < 3; w++)
        if (~context->live_names[w]) {
            int k = std::countr_zero(~context->live_names[w]);

            context->live_names[w] |= 1ull << k;
            return w * 64 + k;
        }
    virbuild_fail(e, virbuild_failure(VirbuildFailureOutOfNames));
}

int virbuild_ftreg(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    for (int r = VIRBUILD_FLOAT_REGISTER_FIRST; r < VIRBUILD_REGISTER_NONE; r++)
        if (!(context->live_float_names >> (r - VIRBUILD_FLOAT_REGISTER_FIRST) &
              1)) {
            context->live_float_names |= 1ull
                                         << (r - VIRBUILD_FLOAT_REGISTER_FIRST);
            return r;
        }
    virbuild_fail(e, virbuild_failure(VirbuildFailureOutOfFloatNames));
}

void virbuild_tfree(CodegenContext *e, int r)
{
    VirbuildContext *context = e->vir_builder;

    if (r >= 0 && r < VIRBUILD_FLOAT_REGISTER_FIRST)
        context->live_names[r / 64] &= ~(1ull << (r % 64));
    else if (r >= VIRBUILD_FLOAT_REGISTER_FIRST && r < VIRBUILD_REGISTER_NONE)
        context->live_float_names &=
            ~(1ull << (r - VIRBUILD_FLOAT_REGISTER_FIRST));
}

void virbuild_tkeep(CodegenContext *e, int r)
{
    VirbuildContext *context = e->vir_builder;

    if (r >= 0 && r < VIRBUILD_FLOAT_REGISTER_FIRST)
        context->live_names[r / 64] |= 1ull << (r % 64);
    else if (r >= VIRBUILD_FLOAT_REGISTER_FIRST && r < VIRBUILD_REGISTER_NONE)
        context->live_float_names |= 1ull
                                     << (r - VIRBUILD_FLOAT_REGISTER_FIRST);
}

int virbuild_nfree(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    return 192 - std::popcount(context->live_names[0]) -
           std::popcount(context->live_names[1]) -
           std::popcount(context->live_names[2]);
}

int virbuild_nffree(CodegenContext *e)
{
    return 63 - std::popcount(e->vir_builder->live_float_names);
}

void virbuild_mov(CodegenContext *e, int rd, int rs)
{
    if (rd == rs)
        return;
    virbuild_register_write(e, rd, virbuild_register_read_raw(e, rs));
}

int virbuild_toreg(CodegenContext *e, CodegenValue *v)
{
    int r = 0;

    if (v->kind == CodegenValueRegister)
        return v->register_number;
    r = virbuild_treg(e);
    vir::Type selected{};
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

/* a pointer in *v as the number that is its address: what is added to it then is a sum of integers, which may reach
   another object, where ptradd's may not (SPEC-vir 6.7) */
void virbuild_number(CodegenContext *e, CodegenValue *v)
{
    if (virbuild_walker_value_type(e, v) != vir::Type::Ptr)
        return;
    uint32_t number = virbuild_walker_value_get(e, v, vir::Type::I64);
    int r = virbuild_result_register_pick(e, v, nullptr);
    virbuild_register_write(e, r, number);
    *v = CodegenValue{.kind = CodegenValueRegister,
                      .register_number = static_cast<uint8_t>(r)};
}

/* whether v is a pointer in VIR, and no number that is an address */
bool virbuild_is_pointer(CodegenContext *e, CodegenValue v)
{
    return virbuild_walker_value_type(e, &v) == vir::Type::Ptr;
}

/* a result's name: a's if a is in an integer name, else a new one; b's freed */
int virbuild_result_register_pick(CodegenContext *e, const CodegenValue *a,
                                  const CodegenValue *b)
{
    int r = 0;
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

CodegenValue virbuild_bin(CodegenContext *e, int op, int size, bool sgn,
                          CodegenValue a, CodegenValue b)
{
    vir::Type ty = virbuild_integer_type(size), at{}, bt{};
    vir::Op vop{};
    uint32_t x = 0, y = 0;
    int r = 0;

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
        virbuild_fail(e, virbuild_failure(VirbuildFailureUnsupportedOperator));
    }
    uint8_t fl = 0;
    if (sgn && !e->unit->options->wrapv &&
        (vop == vir::Op::Add || vop == vir::Op::Sub || vop == vir::Op::Mul)) {
        fl = vir::VirInsnFlagNsw;
    } else {
        fl = 0;
    }
    if (vop == vir::Op::Mul && (fl & vir::VirInsnFlagNsw) &&
        (size == 4 || size == 8) && b.kind == CodegenValueConstant) {
        int64_t limit = INT64_MAX;
        if (size == 4)
            limit = INT32_MAX;
        if (b.integer > 0 && b.integer <= limit &&
            std::has_single_bit(static_cast<uint64_t>(b.integer))) {
            vop = vir::Op::Shl;
            b.integer = std::countr_zero(static_cast<uint64_t>(b.integer));
        }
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

CodegenValue virbuild_un(CodegenContext *e, int op, int size, CodegenValue a)
{
    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_result_register_pick(e, &a, nullptr);

    vir::Op selected{};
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

void virbuild_ext(CodegenContext *e, int r, int from, bool sgn)
{
    uint32_t v = 0;

    if (from >= 8)
        return;
    v = virbuild_register_read_raw(e, r);
    if (e->vir_builder->f.insns[v].op ==
        vir::Op::Iconst) { /* a constant: folded */
        uint64_t x = e->vir_builder->f.insns[v].b |
                     static_cast<uint64_t>(e->vir_builder->f.insns[v].c) << 32;
        int sh = 64 - 8 * from;

        if (sgn) {
            x = static_cast<uint64_t>(static_cast<int64_t>(x << sh) >> sh);
        } else {
            x = x << sh >> sh;
        }
        vir::Type selected{};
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
        virbuild_fail(e, virbuild_failure(VirbuildFailureFloatExtension));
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

uint32_t virbuild_integer_condition_code(int op, bool sgn)
{
    switch (op) {
    case lex::LexTokenEqualEqual:
        return 0;
    case lex::LexTokenExclamationEqual:
        return 1;
    case lex::LexTokenLess: {
        if (sgn) {
            return 2;
        }
        return 6;
    }
    case lex::LexTokenLessEqual: {
        if (sgn) {
            return 3;
        }
        return 7;
    }
    case lex::LexTokenGreater: {
        if (sgn) {
            return 4;
        }
        return 8;
    }
    default: {
        if (sgn) {
            return 5;
        }
        return 9;
    }
    }
}

static uint32_t virbuild_integer_compare(CodegenContext *e, int op, int size,
                                         bool sgn, CodegenValue *a,
                                         CodegenValue *b)
{
    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = 0, y = 0;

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

CodegenValue virbuild_cmp(CodegenContext *e, int op, int size, bool sgn,
                          CodegenValue a, CodegenValue b)
{
    uint32_t c = virbuild_integer_compare(e, op, size, sgn, &a, &b);
    int r = virbuild_result_register_pick(e, &a, &b);

    virbuild_register_write(e, r, c);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

/* to lbl if c (an i32 or i64) is nonzero, else on */
void virbuild_branch_if(CodegenContext *e, uint32_t c, uint32_t lbl, bool nz)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t t = virbuild_label_block(e, lbl), f = virbuild_block_new(e);

    uint32_t selected = 0;
    if (nz) {
        selected = t;
    } else {
        selected = f;
    }
    uint32_t selected_2 = 0;
    if (nz) {
        selected_2 = f;
    } else {
        selected_2 = t;
    }
    virbuild_insn_append(e, vir::Op::Brif, vir::Type::Void, 0, c, selected,
                         selected_2);
    context->current_block = f;
}

/* the number of the next instruction made */
uint32_t virbuild_insn_count(const CodegenContext *e)
{
    return e->vir_builder->f.insn_count;
}

/* the last branch to lbl that was made from instruction `first` on is seldom taken, or `taken` */
void virbuild_branch_expect(CodegenContext *e, uint32_t first, uint32_t lbl,
                            bool taken)
{
    vir::Function *f = &e->vir_builder->f;
    const uint32_t to = virbuild_label_block(e, lbl);

    for (uint32_t i = f->insn_count; i-- > first;) {
        vir::Insn &in = f->insns[i];
        if (in.op != vir::Op::Brif || (in.b != to && in.c != to))
            continue;
        in.flags &= static_cast<uint16_t>(
            ~(vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely));
        in.flags |= (in.b == to) == taken ? vir::VirInsnFlagLikely
                                          : vir::VirInsnFlagUnlikely;
        return;
    }
}

void virbuild_cmpbr(CodegenContext *e, int op, int size, bool sgn,
                    CodegenValue a, CodegenValue b, uint32_t lbl)
{
    uint32_t c = virbuild_integer_compare(e, op, size, sgn, &a, &b);

    if (a.kind == CodegenValueRegister)
        virbuild_tfree(e, a.register_number);
    if (b.kind == CodegenValueRegister)
        virbuild_tfree(e, b.register_number);
    virbuild_branch_if(e, c, lbl, true);
}

void virbuild_brz(CodegenContext *e, CodegenValue a, int size, bool nz,
                  uint32_t lbl)
{
    vir::Type t = virbuild_walker_value_type(e, &a);
    uint32_t c = 0;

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

void virbuild_switch_bitset(CodegenContext *e, int r, int size,
                            const EmSwitchBitsetRecipe *recipe, uint32_t target,
                            uint32_t dflt)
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

void virbuild_switch_table(CodegenContext *e, int r, int size,
                           const EmSwitchCase *cases, uint32_t n, uint32_t dflt)
{
    /* one case range, unsigned, and its target block */
    struct VirbuildSwitchRange {
        uint64_t lo, hi, target;
    };
    VirbuildContext *context = e->vir_builder;
    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = virbuild_register_read(e, r, ty), st = 3, m = 0;
    uint64_t mask = 0xffffffffull;
    if (size == 8)
        st = 5, mask = ~0ull;
    auto *c3 = static_cast<VirbuildSwitchRange *>(
        malloc(static_cast<size_t>(2 * n + 1) * sizeof(VirbuildSwitchRange)));
    uint32_t o = 0;

    if (!c3)
        virbuild_fail(e, virbuild_failure(VirbuildFailureOutOfMemory));
    /* VIR's cases are unsigned and sorted: a range across the sign splits in two */
    for (const auto &entry : common::vspan(cases, n)) {
        uint64_t lo = static_cast<uint64_t>(entry.lo) & mask,
                 hi = static_cast<uint64_t>(entry.hi) & mask,
                 t = virbuild_label_block(e, entry.target);

        if (lo > hi) {
            c3[m++] = {.lo = lo, .hi = mask, .target = t};
            lo = 0;
        }
        c3[m++] = {.lo = lo, .hi = hi, .target = t};
    }
    std::sort(
        c3, c3 + m,
        [](const VirbuildSwitchRange &left, const VirbuildSwitchRange &right) {
            return left.lo < right.lo;
        });
    o = virbuild_extra_append(e, &m, 1);
    uint32_t range_words = virbuild_extra_append(e, nullptr, m * st);
    for (uint32_t k = 0; k < m; k++) {
        uint64_t lo = c3[k].lo, hi = c3[k].hi;
        uint32_t *w = &context->f.extra[range_words + k * st];

        if (size == 8) {
            w[0] = static_cast<uint32_t>(lo),
            w[1] = static_cast<uint32_t>(lo >> 32),
            w[2] = static_cast<uint32_t>(hi),
            w[3] = static_cast<uint32_t>(hi >> 32);
        } else {
            w[0] = static_cast<uint32_t>(lo), w[1] = static_cast<uint32_t>(hi);
        }
        w[st - 1] = static_cast<uint32_t>(c3[k].target);
    }
    free(c3);
    virbuild_block_terminate(e, vir::Op::Switch, x,
                             virbuild_label_block(e, dflt), o, 0);
    e->is_reachable = false;
}

/* __int128 and _BitInt: not in 1.0 (SPEC 19) */
bool virbuild_ldmem()
{
    return true;
}
bool virbuild_i128mem()
{
    return true;
}
/* The walker represents an __int128 as the address of a 16-byte object, its arithmetic two
 * words (any target; a helper call: lower-call.cpp). */

CodegenValue virbuild_wide_pack(CodegenContext *e, uint32_t lo, uint32_t hi)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 8,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};
    int q = virbuild_treg(e);
    virbuild_register_write(e, q, lo);
    virbuild_store(e, q, &at, 8);
    codegen_lvalue_advance(&at, 8);
    virbuild_register_write(e, q, hi);
    virbuild_store(e, q, &at, 8);
    virbuild_tfree(e, q);
    at.offset -= 8;
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)(virbuild_laddr(e, &at)));
}

void virbuild_wide_unpack(CodegenContext *e, CodegenValue v, uint32_t *words)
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
using codegen::virbuild_wide_unpack;

CodegenValue virbuild_wconst(CodegenContext *e, I128 v)
{
    return virbuild_wide_pack(
        e,
        virbuild_constant_integer(
            e, vir::Type::I64, static_cast<int64_t>(static_cast<uint64_t>(v))),
        virbuild_constant_integer(e, vir::Type::I64,
                                  static_cast<int64_t>(static_cast<uint64_t>(
                                      static_cast<U128>(v) >> 64))));
}
CodegenValue virbuild_wbitint(CodegenContext *e, CodegenValue v, unsigned bits,
                              bool sgn)
{
    /* a _BitInt(65..127) in its 16-byte object: the high word extended
       from bit bits - 64, as x64_wbitint */
    if (bits >= 128)
        return v;
    if (bits <= 64)
        virbuild_fail(e, virbuild_failure(VirbuildFailureBitPreciseInteger));
    std::array<uint32_t, 2> w;
    virbuild_wide_unpack(e, v, w.data());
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
static constexpr unsigned VIRBUILD_BIG_WORDS_MAX =
    128; /* (_BitInt(8192): its words in SSA) */

unsigned virbuild_big_word_count(CodegenContext *e, cc::AstQualifiedType t)
{
    unsigned n =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t)) / 8;
    if (!n || n > VIRBUILD_BIG_WORDS_MAX)
        virbuild_fail(e, virbuild_failure(VirbuildFailureBitPreciseInteger));
    return n;
}

/* the n words of v, an object's address or a constant (small, extended) */
void virbuild_big_words(CodegenContext *e, CodegenValue v, unsigned n,
                        uint32_t *w)
{
    if (v.kind == CodegenValueConstant) {
        I128 k = v.integer;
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
    cc::Unit *c = e->compile_context;
    unsigned n = virbuild_big_word_count(e, t), rem = ast_type(c, t)->n & 63;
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
        codegen_lvalue_advance(&at, 8);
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
    std::array<uint32_t, 2 * VIRBUILD_BIG_WORDS_MAX> w;
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> d;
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
    for (unsigned i = 1; i < n; i++) {
        uint32_t equal = virbuild_big_cmp(e, 0, w[n + i], d[i]);
        uint32_t above = virbuild_big_cmp(e, 9, w[n + i], d[i]);

        ge = virbuild_insn_append(e, vir::Op::Select, vir::Type::I32, 0, equal,
                                  ge, above);
    }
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

CodegenValue virbuild_bigconst(CodegenContext *e, cc::AstQualifiedType t,
                               const uint32_t *words, I128 small)
{
    unsigned n = virbuild_big_word_count(e, t);
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> w;
    for (unsigned i = 0; i < n; i++) {
        uint64_t word = 0;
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
    return virbuild_big_pack(e, t, w.data());
}
CodegenValue virbuild_bigbin(CodegenContext *e, int op, cc::AstQualifiedType t,
                             CodegenValue a, CodegenValue b)
{
    vir::Op opcode{};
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
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> x;
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> y;
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> r;
    virbuild_big_words(e, a, n, x.data());
    bool sgn = virbuild_walk_type_is_signed(e->compile_context, t);
    if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) {
        bool right = op == lex::LexTokenGreaterGreater;
        uint32_t fill = virbuild_big_k(e, 0);
        if (right && sgn)
            fill = virbuild_big_op(e, vir::Op::Ashr, x[n - 1],
                                   virbuild_big_k(e, 63));
        virbuild_big_shift(e, x.data(), n, virbuild_big_count(e, b), right,
                           fill, r.data());
        return virbuild_big_pack(e, t, r.data());
    }
    virbuild_big_words(e, b, n, y.data());
    switch (op) {
    case lex::LexTokenStar:
        virbuild_big_multiply(e, x.data(), y.data(), n, r.data());
        return virbuild_big_pack(e, t, r.data());
    case lex::LexTokenSlash:
    case lex::LexTokenPercent:
        virbuild_big_divide(e, x.data(), y.data(), n, sgn,
                            op == lex::LexTokenSlash, r.data());
        return virbuild_big_pack(e, t, r.data());
    default:
        break;
    }
    if (opcode == vir::Op::Nop)
        virbuild_fail(e, virbuild_failure(VirbuildFailureBitPreciseInteger));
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
    return virbuild_big_pack(e, t, r.data());
}
CodegenValue virbuild_bigcmp(CodegenContext *e, int op, cc::AstQualifiedType t,
                             CodegenValue a, CodegenValue b)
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
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType element = ast_type(c, vt)->base;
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
    VirbuildContext *context = e->vir_builder;
    uint32_t *held = virbuild_variable_find(e, context->current_block,
                                            static_cast<uint32_t>(rs));
    const vir::Insn *in = nullptr;

    if (held)
        in = &context->f.insns[*held];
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
    VirbuildContext *context = e->vir_builder;
    uint32_t *held = virbuild_variable_find(e, context->current_block,
                                            static_cast<uint32_t>(r));

    if (!held || context->f.insns[*held].op != vir::Op::Iconst)
        return false;
    *out = static_cast<int64_t>(context->f.insns[*held].b |
                                static_cast<uint64_t>(context->f.insns[*held].c)
                                    << 32);
    return true;
}

/* an unsigned lane divided by a power of two is a shift right: the divisor's
   shift count, or -1 */
static int virbuild_divide_shift(CodegenContext *e, int op,
                                 cc::AstQualifiedType vt, bool a_vector,
                                 bool b_vector, int rb)
{
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType element = ast_type(c, vt)->base;
    int64_t divisor = 0;

    if (op != lex::LexTokenSlash || !a_vector || b_vector ||
        codegen_type_is_float(c, element) ||
        virbuild_walk_type_is_signed(c, element) ||
        !virbuild_register_constant(e, rb, &divisor) || divisor <= 0 ||
        !std::has_single_bit(static_cast<uint64_t>(divisor)))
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
    cc::Unit *c = e->compile_context;
    X64VectorPlan p{};
    const vir::Type type = vir::Type::I64x2;
    auto size =
        static_cast<unsigned>(codegen_type_size(c, ast_type(c, vt)->base));

    if (!x64_vector_plan_get(e, op, vt, a_vector, b_vector, unary, &p))
        return false;
    auto operand = [&](bool vector, int r) {
        if (vector)
            return virbuild_vector_load(e, type, 8, r, at);
        return virbuild_vector_splat64(e, r, size);
    };
    auto x86 = [&](uint32_t code, uint32_t x, uint32_t y) {
        return virbuild_insn_append(e, vir::Op::X86, type, 0, x, y, code);
    };
    uint32_t x = 0, y = 0;

    if (unary) {
        /* -a is 0 - a, ~a is a xor all ones */
        y = operand(true, ra);
        x = virbuild_vector_constant64(e, 0);
        if (op == lex::LexTokenTilde) {
            x = x86(x64_x86_operator_code("pcmpeqd"), x, x);
            x = virbuild_insn_append(e, vir::Op::Xor, type, 0, x, y, 0);
        } else {
            x = x86(p.code, x, y);
        }
        virbuild_vector_store(e, x, type, to);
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
        x = virbuild_insn_append(e, vir::Op::Xor, type, 0, x, flip, 0);
        y = virbuild_insn_append(e, vir::Op::Xor, type, 0, y, flip, 0);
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
            virbuild_insn_append(e, vir::Op::And, type, 0, even,
                                 virbuild_vector_constant64(e, 0xffffffff), 0);
        x = virbuild_insn_append(e, vir::Op::Or, type, 0, low, odd, 0);
    } else {
        x = x86(p.code, x, y);
    }
    if (p.invert) {
        uint32_t ones = x86(x64_x86_operator_code("pcmpeqd"), x, x);
        x = virbuild_insn_append(e, vir::Op::Xor, type, 0, x, ones, 0);
    }
    virbuild_vector_store(e, x, type, to);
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
    auto size = static_cast<unsigned>(codegen_type_size(
        e->compile_context, ast_type(e->compile_context, vt)->base));
    if (unary && op == lex::LexTokenTilde &&
        !codegen_type_is_float(e->compile_context,
                               ast_type(e->compile_context, vt)->base)) {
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
                               ast_type(e->compile_context, vt)->base) &&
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
                              ast_type(e->compile_context, vt)->base)) {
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
                              ast_type(e->compile_context, vt)->base) &&
        x64_x86_operation_code(e, op, vt, &code, &swapped)) {
        /* a float vector and a scalar: the scalar's bits in every lane */
        type = virbuild_vector_type(e, vt, &lane);
        uint32_t x = 0, y = 0, splat = 0;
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

/* what build(FunctionBuilder &) makes without a new block, in the current
   block (as virbuild_block_insn_append) */
static void virbuild_with_builder(CodegenContext *e, auto build)
{
    vir::Function *f = &e->vir_builder->f;
    const uint32_t last = f->block_count - 1;
    const uint32_t count = f->blocks[last].insn_count;
    const uint32_t start = f->insn_count;
    gen::FunctionBuilder builder(f, e->msabi);

    vir::location_add(f,
                      codegen::debug_location_encode(e, e->current_location));
    build(builder);
    if (vir::is_failed() || f->block_count - 1 != last)
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    f->blocks[last].insn_count = count;
    vir::Block &block = f->blocks[e->vir_builder->current_block];
    if (block.first == VIRBUILD_BLOCK_NONE)
        block.first = start;
    block.insn_count = f->insn_count - block.first;
}

/* the scalar whose lanes WebAssembly's instructions work on; false: a type
   they do not have */
static bool virbuild_wasm_lane(const CodegenContext *e, cc::AstQualifiedType t,
                               gen::Scalar *lane)
{
    cc::Unit *c = e->compile_context;
    const uint64_t size = codegen_type_size(c, t);

    if (!virbuild_has_wasm_simd(e) || size > 8 || !std::has_single_bit(size))
        return false;
    if (codegen_type_is_float(c, t)) {
        *lane = gen::Scalar::F64;
        if (size == 4)
            *lane = gen::Scalar::F32;
        return size >= 4;
    }
    static constexpr std::array<std::array<gen::Scalar, 2>, 4> integers = {
        {{gen::Scalar::U8, gen::Scalar::I8},
         {gen::Scalar::U16, gen::Scalar::I16},
         {gen::Scalar::U32, gen::Scalar::I32},
         {gen::Scalar::U64, gen::Scalar::I64}}};
    *lane = integers[static_cast<size_t>(std::countr_zero(size))]
                    [static_cast<size_t>(virbuild_walk_type_is_signed(c, t))];
    return true;
}

/* the vector whose address is in a register */
static gen::LaneOperand virbuild_wasm_vector(CodegenContext *e, int r)
{
    return {.address = {virbuild_register_read(e, r, vir::Type::Ptr),
                        vir::Type::Ptr}};
}

static gen::LaneOperand virbuild_wasm_result(CodegenContext *e,
                                             const CodegenLvalue *d)
{
    CodegenLvalue whole = *d;
    const int r = virbuild_laddr(e, &whole);
    gen::LaneOperand out = virbuild_wasm_vector(e, r);
    virbuild_tfree(e, r);
    out.align = 16;
    return out;
}

static bool virbuild_wasm_vector_operation(CodegenContext *e, int op,
                                           cc::AstQualifiedType vt,
                                           bool a_vector, bool b_vector, int ra,
                                           int rb, const CodegenLvalue *d,
                                           bool unary)
{
    cc::Unit *c = e->compile_context;
    const cc::AstQualifiedType element = ast_type(c, vt)->base;
    gen::Scalar lane{};

    if (codegen_type_is_bool_vector(c, vt) ||
        !virbuild_wasm_lane(e, element, &lane))
        return false;
    const uint64_t count = codegen_type_size(c, vt) / gen::scalar_size(lane);
    const bool shift =
        op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater;
    vir::Type type = vir::Type::I32;
    if (gen::scalar_is_float(lane))
        type = virbuild_float_type(e, element);
    else if (gen::scalar_size(lane) == 8)
        type = vir::Type::I64;
    /* (a shift's count is an i32) */
    auto every = [&](int r, vir::Type as) {
        return gen::LaneOperand{
            .every = {virbuild_register_read(e, r, as), as}};
    };
    gen::LaneOperand x;
    gen::LaneOperand y;
    if (a_vector)
        x = virbuild_wasm_vector(e, ra);
    else
        x = every(ra, type);
    if (!unary && b_vector)
        y = virbuild_wasm_vector(e, rb);
    else if (!unary && shift)
        y = every(rb, vir::Type::I32);
    else if (!unary)
        y = every(rb, type);
    const gen::LaneOperand out = virbuild_wasm_result(e, d);
    struct BinaryRow {
        int token;
        gen::Binary operation;
    };
    static constexpr std::array<BinaryRow, 9> binaries = {
        {{.token = lex::LexTokenPlus, .operation = gen::Binary::Add},
         {.token = lex::LexTokenMinus, .operation = gen::Binary::Sub},
         {.token = lex::LexTokenStar, .operation = gen::Binary::Mul},
         {.token = lex::LexTokenSlash, .operation = gen::Binary::Div},
         {.token = lex::LexTokenAmpersand, .operation = gen::Binary::And},
         {.token = lex::LexTokenPipe, .operation = gen::Binary::Or},
         {.token = lex::LexTokenCaret, .operation = gen::Binary::Xor},
         {.token = lex::LexTokenLessLess, .operation = gen::Binary::Shl},
         {.token = lex::LexTokenGreaterGreater,
          .operation = gen::Binary::Shr}}};
    struct CompareRow {
        int token;
        gen::Compare operation;
    };
    static constexpr std::array<CompareRow, 6> compares = {
        {{.token = lex::LexTokenEqualEqual, .operation = gen::Compare::Eq},
         {.token = lex::LexTokenExclamationEqual,
          .operation = gen::Compare::Ne},
         {.token = lex::LexTokenLess, .operation = gen::Compare::Lt},
         {.token = lex::LexTokenLessEqual, .operation = gen::Compare::Le},
         {.token = lex::LexTokenGreater, .operation = gen::Compare::Gt},
         {.token = lex::LexTokenGreaterEqual, .operation = gen::Compare::Ge}}};
    bool made = false;

    virbuild_with_builder(e, [&](gen::FunctionBuilder &builder) {
        gen::WasmLaneOperations lanes(builder);
        if (unary && op == lex::LexTokenMinus) {
            made = lanes.negate(out, lane, count, x);
        } else if (unary && op == lex::LexTokenTilde) {
            made = lanes.complement(out, lane, count, x);
        } else if (unary && op == lex::LexTokenExclamation) {
            if (gen::scalar_is_float(lane))
                y.every = builder.floating(type, 0);
            else
                y.every = builder.integer(type, 0);
            made = lanes.compare(out, gen::Compare::Eq, lane, count, x, y);
        } else if (!unary) {
            for (const BinaryRow &row : binaries)
                if (row.token == op)
                    made = lanes.binary(out, row.operation, lane, count, x, y);
            for (const CompareRow &row : compares)
                if (row.token == op)
                    made = lanes.compare(out, row.operation, lane, count, x, y);
        }
    });
    return made;
}

static bool virbuild_wasm_vector_convert(CodegenContext *e, int ra,
                                         cc::AstQualifiedType from,
                                         cc::AstQualifiedType to,
                                         const CodegenLvalue *d)
{
    cc::Unit *c = e->compile_context;
    gen::Scalar source{};
    gen::Scalar target{};

    if (codegen_type_is_bool_vector(c, from) ||
        codegen_type_is_bool_vector(c, to) ||
        !virbuild_wasm_lane(e, ast_type(c, from)->base, &source) ||
        !virbuild_wasm_lane(e, ast_type(c, to)->base, &target))
        return false;
    const gen::LaneOperand x = virbuild_wasm_vector(e, ra);
    const gen::LaneOperand out = virbuild_wasm_result(e, d);
    const uint64_t count = codegen_type_size(c, to) / gen::scalar_size(target);
    if (count != codegen_type_size(c, from) / gen::scalar_size(source))
        return false;
    bool made = false;
    virbuild_with_builder(e, [&](gen::FunctionBuilder &builder) {
        made = gen::WasmLaneOperations(builder).convert(out, target, count, x,
                                                        source);
    });
    return made;
}

/* __builtin_convertvector between signed dwords and floats: one instruction
   on the whole vector (16 bytes; 32 and 64 where the function may hold them) */
bool virbuild_vector_convert(CodegenContext *e, int ra,
                             cc::AstQualifiedType from, cc::AstQualifiedType to,
                             const CodegenLvalue *d)
{
    cc::Unit *c = e->compile_context;

    if (target_is_wasm(c))
        return virbuild_wasm_vector_convert(e, ra, from, to, d);
    if (!target_is_x64(c) || x64_target_has_no_simd(e) ||
        codegen_type_is_bool_vector(c, from) ||
        codegen_type_is_bool_vector(c, to))
        return false;
    cc::AstQualifiedType fe = ast_type(c, from)->base,
                         te = ast_type(c, to)->base;
    uint64_t bytes = codegen_type_size(c, from);

    if (codegen_type_is_float(c, fe) && codegen_type_is_float(c, te) &&
        ast_type_kind(c, fe) != cc::AstTypeKind::Bfloat16 &&
        ast_type_kind(c, te) != cc::AstTypeKind::Bfloat16 &&
        ((codegen_type_size(c, fe) == 2 && codegen_type_size(c, te) == 4) ||
         (codegen_type_size(c, fe) == 4 && codegen_type_size(c, te) == 2))) {
        /* half floats: vcvtph2ps and vcvtps2ph (round to nearest), 8 or 16
           lanes (F16C; the 16-lane one on zmm) */
        bool widen = codegen_type_size(c, fe) == 2;
        uint64_t half_bytes = codegen_type_size(c, fe), lanes = 0;

        if (widen)
            lanes = bytes / half_bytes;
        else
            lanes = bytes / 4;
        if (lanes != 8 && lanes != 16)
            return false;
        if (!x64::x86_feature_has(
                cc::x86_features_get(c, e->walk_state->function_symbol),
                X86_FEATURE_F16C))
            return false;
        vir::Type narrow_type = virbuild_wide_type(e, lanes * 2),
                  float_type = virbuild_wide_type(e, lanes * 4);

        if (lanes == 8)
            narrow_type = vir::Type::I64x2;
        if (narrow_type == vir::Type::Void || float_type == vir::Type::Void)
            return false;
        uint32_t held = 0, converted = 0;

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
        x64::x86_feature_has(
            cc::x86_features_get(c, e->walk_state->function_symbol),
            X86_FEATURE_AVX512DQ)) {
        /* quadwords to floats or doubles: AVX512DQ's vcvt[u]qq2ps and pd, 8
           lanes at a time */
        bool to_float = codegen_type_size(c, te) == 4,
             sign = virbuild_walk_type_is_signed(c, fe);
        const char *mnemonic = nullptr;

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
        vir::Type source_type = virbuild_wide_type(e, 64), result_type{};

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
        codegen_type_size(c, fe) < codegen_type_size(c, te) &&
        codegen_type_size(c, te) <= 8 && bytes >= 16) {
        /* wider integers: vpmovzx or vpmovsx, a ymm or zmm from each half- or
           quarter-register */
        const auto ratio = static_cast<unsigned>(codegen_type_size(c, te) /
                                                 codegen_type_size(c, fe));
        if (codegen_type_size(c, to) != ratio * bytes)
            return false;
        unsigned source_bytes = 32 / ratio;
        vir::Type result_type = virbuild_wide_type(e, 32);

        if (virbuild_wide_type(e, 64) != vir::Type::Void &&
            bytes % (64 / ratio) == 0) {
            source_bytes = 64 / ratio;
            result_type = virbuild_wide_type(e, 64);
        }
        if (source_bytes < 16)
            return false;
        if (result_type == vir::Type::Void || bytes % source_bytes)
            return false;
        vir::Type source_type = vir::Type::I64x2;

        if (source_bytes == 32)
            source_type = virbuild_wide_type(e, 32);
        static constexpr std::array<char, 9> letters = {0, 'b', 'w', 0,  'd',
                                                        0, 0,   0,   'q'};
        std::array<char, 9> extend = {'p', 'm', 'o', 'v', 'z', 'x'};

        if (virbuild_walk_type_is_signed(c, fe))
            extend[4] = 's';
        extend[6] = letters[codegen_type_size(c, fe)];
        extend[7] = letters[codegen_type_size(c, te)];
        uint32_t code = x64_x86_operator_code(extend.data()) | X64X86Unary;
        if (result_type == vir::Type::I64x8 &&
            !x64_x86_code_exists_on_zmm(code))
            return false;

        for (uint64_t at = 0; at < bytes; at += source_bytes) {
            CodegenLvalue part = *d;

            part.offset += static_cast<int64_t>(at * ratio);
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
    cc::Unit *c = e->compile_context;
    if (!target_is_x64(c))
        return false;
    vir::Type wide = virbuild_wide_type(e, bytes);

    /* (a floating comparison goes by halves: its one-instruction form on the
       whole vector compares with the wrong predicate) */
    bool floating_compare =
        codegen_type_is_float(c, ast_type(c, vt)->base) &&
        (op == lex::LexTokenEqualEqual || op == lex::LexTokenExclamationEqual ||
         op == lex::LexTokenLess || op == lex::LexTokenLessEqual ||
         op == lex::LexTokenGreater || op == lex::LexTokenGreaterEqual);

    if (wide != vir::Type::Void && unary && op == lex::LexTokenTilde &&
        !codegen_type_is_float(c, ast_type(c, vt)->base)) {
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
        X64VectorPlan plan = {};
        if (x64_vector_plan_get(e, op, vt, true, true, false, &plan) &&
            !plan.dwords && (plan.bias || plan.invert) &&
            (wide == vir::Type::I64x4 ||
             x64_x86_code_exists_on_zmm(plan.code))) {
            /* != and the unsigned comparisons: a signed one of the operands
               with their sign bits flipped, its result inverted */
            const uint32_t flip = x64_x86_operator_code("pxor");
            uint32_t x = virbuild_vector_load(e, wide, 8, ra, at);
            uint32_t y = virbuild_vector_load(e, wide, 8, rb, at);
            if (plan.swap)
                std::swap(x, y);
            if (plan.bias) {
                const auto lane_bits = static_cast<unsigned>(
                    8 * codegen_type_size(c, ast_type(c, vt)->base));
                uint64_t signs = 0;
                for (unsigned bit = lane_bits - 1; bit < 64; bit += lane_bits)
                    signs |= uint64_t{1} << bit;
                const uint32_t sign = virbuild_insn_append(
                    e, vir::Op::Vsplat, wide, 0,
                    virbuild_constant_integer(e, vir::Type::I64,
                                              static_cast<int64_t>(signs)),
                    0, 0);
                x = virbuild_insn_append(e, vir::Op::X86, wide, 0, x, sign,
                                         flip);
                y = virbuild_insn_append(e, vir::Op::X86, wide, 0, y, sign,
                                         flip);
            }
            uint32_t made =
                virbuild_insn_append(e, vir::Op::X86, wide, 0, x, y, plan.code);
            if (plan.invert) {
                const uint32_t ones = virbuild_insn_append(
                    e, vir::Op::Vsplat, wide, 0,
                    virbuild_constant_integer(e, vir::Type::I64, -1), 0, 0);
                made = virbuild_insn_append(e, vir::Op::X86, wide, 0, made,
                                            ones, flip);
            }
            virbuild_vector_store(e, made, wide, d);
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
        auto size =
            static_cast<unsigned>(codegen_type_size(c, ast_type(c, vt)->base));
        const char *mnemonic = "cmpps";

        if (size == 8)
            mnemonic = "cmppd";
        uint32_t code = x64_x86_operator_code(mnemonic) | X64X86Immediate |
                        static_cast<uint32_t>(predicate) << 16;
        uint32_t x = 0, y = 0;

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
        codegen_type_is_float(c, ast_type(c, vt)->base)) {
        /* -a on a wide float vector: the sign bit flipped */
        auto sign_bits = static_cast<int64_t>(0x8000000000000000);

        if (codegen_type_size(c, ast_type(c, vt)->base) == 4)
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
        auto size =
            static_cast<unsigned>(codegen_type_size(c, ast_type(c, vt)->base));
        bool known = false;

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
            uint32_t splat = 0;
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
    virbuild_fail(e, virbuild_failure(VirbuildFailureVectorOperation));
}

/* the walker's vector operation: whole registers, or several of them (a
   64-byte vector in an AVX2 function is two ymm operations) */
bool virbuild_vector_operation(CodegenContext *e, int op,
                               cc::AstQualifiedType vt, bool a_vector,
                               bool b_vector, int ra, int rb,
                               const CodegenLvalue *d, bool unary)
{
    cc::Unit *c = e->compile_context;
    if (target_is_wasm(c))
        return virbuild_wasm_vector_operation(e, op, vt, a_vector, b_vector, ra,
                                              rb, d, unary);
    if (!target_is_x64(c))
        return false;
    unsigned bytes = static_cast<unsigned>(codegen_type_size(c, vt)),
             width = 16;
    cc::AstQualifiedType element = ast_type(c, vt)->base;

    /* (the instructions below are for float and double lanes: a sign bit or a
       cmpps on _Float16, long double or __float128 lanes is wrong) */
    if (codegen_type_is_float(c, element) &&
        codegen_type_size(c, element) != 4 &&
        codegen_type_size(c, element) != 8)
        return false;
    if (bytes <= 16 || !std::has_single_bit(bytes))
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

/* the larger or the smaller of each pair of integer lanes of ra and rb, whole
   registers of type vt, into *d.  False: this target has no such instruction */
bool virbuild_vector_choice(CodegenContext *e, bool larger,
                            cc::AstQualifiedType vt, int ra, int rb,
                            const CodegenLvalue *d)
{
    static constexpr std::array<std::array<std::array<const char *, 4>, 2>, 2>
        names = {{{{{"pminub", "pminuw", "pminud", "pminuq"},
                    {"pminsb", "pminsw", "pminsd", "pminsq"}}},
                  {{{"pmaxub", "pmaxuw", "pmaxud", "pmaxuq"},
                    {"pmaxsb", "pmaxsw", "pmaxsd", "pmaxsq"}}}}};
    cc::Unit *c = e->compile_context;
    const uint64_t bytes = codegen_type_size(c, vt);
    const cc::AstQualifiedType element = ast_type(c, vt)->base;
    const uint64_t lane = codegen_type_size(c, element);
    gen::Scalar wasm_lane{};
    if (virbuild_wasm_lane(e, element, &wasm_lane)) {
        const gen::LaneOperand x = virbuild_wasm_vector(e, ra);
        const gen::LaneOperand y = virbuild_wasm_vector(e, rb);
        const gen::LaneOperand out = virbuild_wasm_result(e, d);
        bool made = false;
        virbuild_with_builder(e, [&](gen::FunctionBuilder &builder) {
            gen::WasmLaneOperations lanes(builder);
            if (larger)
                made = lanes.greatest(out, wasm_lane, bytes / lane, x, y);
            else
                made = lanes.least(out, wasm_lane, bytes / lane, x, y);
        });
        return made;
    }
    if (bytes < 16 || bytes % 16 || lane > 8 ||
        virbuild_wide_type(e, 32) == vir::Type::Void)
        return false;
    uint64_t width = 16;
    vir::Type type = vir::Type::I64x2;
    if (bytes % 64 == 0 && virbuild_wide_type(e, 64) != vir::Type::Void) {
        width = 64;
        type = vir::Type::I64x8;
    } else if (bytes % 32 == 0) {
        width = 32;
        type = vir::Type::I64x4;
    }
    if (lane == 8 && width != 64)
        return false;
    const uint32_t code = x64_x86_operator_code(
        names[static_cast<size_t>(larger)]
             [static_cast<size_t>(virbuild_walk_type_is_signed(c, element))]
             [static_cast<size_t>(std::countr_zero(lane))]);
    for (uint64_t at = 0; at < bytes; at += width) {
        CodegenLvalue part = *d;
        part.offset += static_cast<int64_t>(at);
        virbuild_vector_binary(e, vir::Op::X86, code, type, 8, ra, rb, &part,
                               static_cast<int>(at));
    }
    return true;
}

bool virbuild_vector_pick(CodegenContext *e, const int32_t *from,
                          uint32_t count, uint32_t lane_bytes, int ra, int rb,
                          uint64_t operand_bytes, const CodegenLvalue *d)
{
    if (!virbuild_has_wasm_simd(e))
        return false;
    const gen::LaneOperand x = virbuild_wasm_vector(e, ra);
    const gen::LaneOperand y = virbuild_wasm_vector(e, rb);
    const gen::LaneOperand out = virbuild_wasm_result(e, d);
    bool made = false;
    virbuild_with_builder(e, [&](gen::FunctionBuilder &builder) {
        made = gen::WasmLaneOperations(builder).shuffle(
            out, lane_bytes, count, from, x, y, operand_bytes);
    });
    return made;
}

bool virbuild_vector_shuffle(CodegenContext *e, const int *bytes, int ra,
                             int rb, const CodegenLvalue *d)
{
    if (!target_is_x64(e->compile_context) ||
        !x64_vector_shuffle_exists(e, bytes))
        return false;
    X64X86Shuffle shuffle = {};
    if (!x64_x86_shuffle_code(e, bytes, &shuffle))
        virbuild_fail(e, virbuild_failure(VirbuildFailureVectorOperation));
    virbuild_vector_shuffled(e, &shuffle, ra, rb, d);
    return true;
}
/* a builtin that works on each 128-bit part alone (AVX2, AVX-512): one
 * instruction on the whole vector when `wide` holds it, else on each half */
static CodegenValue virbuild_halved_builtin(CodegenContext *e, uint32_t n,
                                            uint32_t code, bool count,
                                            vir::Type wide)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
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
    const auto size = static_cast<int>(codegen_type_size(c, x->ty));
    for (int at = 0; at < size; at += 16) {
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

/* the arguments of builtin call x that op drops are evaluated for what they
   do */
static void virbuild_dropped_arguments(CodegenContext *e, const cc::Node *x,
                                       const X86Operator &op)
{
    cc::Unit *c = e->compile_context;
    for (uint32_t i = 0; i < x->c; i++) {
        const uint32_t argument = c->lists[x->b + i];
        if (!op.drops(i) || !codegen_expression_has_side_effects(c, argument))
            continue;
        CodegenValue v = virbuild_walk_value_emit(e, argument);
        virbuild_tfree(e, virbuild_walk_value_to_register(e, &v));
    }
}

/* the general register of an AVX-512 mask of this type */
static vir::Type virbuild_mask_type(cc::Unit *c, cc::AstQualifiedType type)
{
    if (codegen_type_size(c, type) == 8)
        return vir::Type::I64;
    return vir::Type::I32;
}

/* the stencils on whole vectors that are one instruction of a register
   (x64_float_builtin_code).  False: not one of them */
static bool virbuild_float_builtin(CodegenContext *e, uint32_t n,
                                   CodegenValue *result)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    X86Operator op;
    if (!x64_float_builtin_code(e, n, &op))
        return false;
    uint64_t bytes = codegen_type_size(c, x->ty);
    vir::Type wide = vir::Type::I64x2;
    if (bytes == 64)
        wide = vir::Type::I64x8;
    else if (bytes == 32)
        wide = vir::Type::I64x4;
    const uint32_t *arg = &c->lists[x->b];
    std::array<int, 3> r = {-1, -1, -1};
    virbuild_dropped_arguments(e, x, op);
    for (unsigned i = 0; i < op.operands; i++) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
        r[i] = virbuild_walk_value_to_register(e, &v);
    }
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};
    if (op.kind == X86Operator::Kind::Dot) {
        std::array<uint32_t, 3> value;
        for (size_t i = 0; i < 3; i++) {
            size_t from = op.order[i];
            /* (a number, not a vector) */
            if ((op.mask_first && !from) || (op.mask_last && from == 2))
                value[i] = virbuild_register_read(
                    e, r[from],
                    virbuild_mask_type(c, ast_node(c, arg[from])->ty));
            else
                value[i] = virbuild_vector_load(e, wide, 8, r[from], 0);
        }
        uint32_t made = virbuild_insn_append(e, vir::Op::X86Dot, wide, op.code,
                                             value[0], value[1], value[2]);
        virbuild_vector_store(e, made, wide, &d);
    } else {
        virbuild_vector_binary(e, vir::Op::X86, op.code, wide, 8,
                               r[op.order[0]], r[op.order[1]], &d, 0);
    }
    for (unsigned i = 0; i < op.operands; i++)
        virbuild_tfree(e, r[i]);
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)virbuild_laddr(e, &d));
    return true;
}

/* lddqu */
static bool virbuild_load_builtin(CodegenContext *e, uint32_t n,
                                  CodegenValue *result)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    if (!codegen::x64_load_code(c, n, fn))
        return false;
    const uint64_t bytes = codegen_type_size(c, x->ty);
    vir::Type type = vir::Type::I64x2;
    if (bytes == 32)
        type = virbuild_wide_type(e, bytes);
    if (type == vir::Type::Void)
        return false;
    CodegenValue v = virbuild_walk_value_emit(e, c->lists[x->b]);
    const int from = virbuild_walk_value_to_register(e, &v);
    const uint32_t made = virbuild_insn_append(
        e, vir::Op::Load, type, virbuild_memory_flags_make(8, 1, false),
        virbuild_register_read(e, from, vir::Type::Ptr), 0, 0);
    virbuild_tfree(e, from);
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = virbuild_walk_slot_temporary(e, bytes, 16)};
    virbuild_vector_store(e, made, type, &d);
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)virbuild_laddr(e, &d));
    return true;
}

/* a load or store of the lanes that a mask names */
static bool virbuild_mask_memory_builtin(CodegenContext *e, uint32_t n,
                                         CodegenValue *result)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    X86Operator op;
    if (!codegen::x64_mask_memory_code(c, n, fn, &op))
        return false;
    const uint32_t *arg = &c->lists[x->b];
    const uint64_t bytes = codegen_type_size(c, ast_node(c, arg[1])->ty);
    vir::Type type = vir::Type::I64x2;
    if (bytes != 16)
        type = virbuild_wide_type(e, bytes);
    if (type == vir::Type::Void)
        return false;
    std::array<int, 3> r = {-1, -1, -1};
    for (size_t i = 0; i < r.size(); i++) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
        r[i] = virbuild_walk_value_to_register(e, &v);
    }
    const uint32_t address = virbuild_register_read(e, r[0], vir::Type::Ptr);
    const uint32_t vector = virbuild_vector_load(e, type, 8, r[1], 0);
    const uint32_t mask = virbuild_register_read(
        e, r[2], virbuild_mask_type(c, ast_node(c, arg[2])->ty));
    if (op.kind == X86Operator::Kind::MaskStore) {
        virbuild_insn_append(e, vir::Op::X86MaskStore, vir::Type::Void, op.code,
                             address, vector, mask);
        *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueNone);
    } else {
        const uint32_t made = virbuild_insn_append(
            e, vir::Op::X86MaskLoad, type, op.code, address, vector, mask);
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset =
                               virbuild_walk_slot_temporary(e, bytes, 16)};
        virbuild_vector_store(e, made, type, &d);
        *result =
            VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                        .register_number = (uint8_t)virbuild_laddr(e, &d));
    }
    for (int held : r)
        virbuild_tfree(e, held);
    return true;
}

/* a builtin whose vectors are of several widths (X86Operator::Kind::Mixed), or
   a vector of any value */
static bool virbuild_mixed_builtin(CodegenContext *e, uint32_t n,
                                   CodegenValue *result)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    X86Operator op;
    if (!x64_mixed_builtin_code(e, n, &op))
        return false;
    auto type_of = [&](cc::AstQualifiedType type) {
        const uint64_t bytes = codegen_type_size(c, type);
        if (bytes == 16)
            return vir::Type::I64x2;
        return virbuild_wide_type(e, bytes);
    };
    vir::Type type = virbuild_mask_type(c, x->ty);
    if (codegen_type_is_vector(c, x->ty))
        type = type_of(x->ty);
    const uint32_t *arg = &c->lists[x->b];
    std::array<vir::Type, 2> from = {type, type};
    for (size_t i = 0; i < op.operands; i++)
        from[i] = type_of(ast_node(c, arg[i])->ty);
    if (type == vir::Type::Void || from[0] == vir::Type::Void ||
        from[1] == vir::Type::Void)
        return false;
    std::array<uint32_t, 2> value = {};
    std::array<int, 2> r = {-1, -1};
    virbuild_dropped_arguments(e, x, op);
    for (size_t i = 0; i < op.operands; i++) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
        r[i] = virbuild_walk_value_to_register(e, &v);
    }
    for (size_t i = 0; i < op.operands; i++) {
        value[op.order[i]] = virbuild_vector_load(e, from[i], 8, r[i], 0);
        virbuild_tfree(e, r[i]);
    }
    if (op.operands == 1)
        value[1] = value[0];
    uint32_t made = 0;
    if (op.kind == X86Operator::Kind::Zero)
        made = virbuild_insn_append(
            e, vir::Op::Vsplat, type, 0,
            virbuild_constant_integer(e, vir::Type::I64, 0), 0, 0);
    else
        made = virbuild_insn_append(e, vir::Op::X86, type, 0, value[0],
                                    value[1], op.code);
    if (op.among) {
        CodegenValue v = virbuild_walk_value_emit(e, arg[op.among]);
        const int mask = virbuild_walk_value_to_register(e, &v);
        made = virbuild_insn_append(e, vir::Op::And, type, 0, made,
                                    virbuild_register_read(e, mask, type), 0);
        virbuild_tfree(e, mask);
    }
    int to = -1;
    if (vir::type_is_vector(type)) {
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset = virbuild_walk_slot_temporary(
                               e, codegen_type_size(c, x->ty), 16)};
        virbuild_vector_store(e, made, type, &d);
        to = virbuild_laddr(e, &d);
    } else {
        to = virbuild_treg(e);
        virbuild_register_write(e, to, made);
    }
    *result = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                          .register_number = (uint8_t)to);
    return true;
}

/* the gathers: vpgatherdd, vgatherdps, vpgatherdq, vgatherdpd; the scale a constant */
static bool virbuild_gather_builtin(CodegenContext *e, uint32_t n,
                                    CodegenValue *result)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    X86Operator op;
    if (!x64_gather_builtin_code(e, n, &op))
        return false;
    const uint32_t *arg = &c->lists[x->b];
    uint64_t bytes = codegen_type_size(c, x->ty);
    vir::Type wide = virbuild_wide_type(e, bytes);
    if (wide == vir::Type::Void)
        return false;
    /* the index vector: as wide as the result, or half of it for qwords */
    uint64_t index_bytes = codegen_type_size(c, ast_node(c, arg[2])->ty);
    vir::Type index_type = wide;

    if (index_bytes == 16)
        index_type = vir::Type::I64x2;
    else if (index_bytes == 32)
        index_type = virbuild_wide_type(e, 32);
    if (index_type == vir::Type::Void)
        return false;
    virbuild_dropped_arguments(e, x, op);
    CodegenValue vb = virbuild_walk_value_emit(e, arg[1]);
    CodegenValue vi = virbuild_walk_value_emit(e, arg[2]);
    int rb = virbuild_walk_value_to_register(e, &vb);
    int ri = virbuild_walk_value_to_register(e, &vi);
    uint32_t mask = 0, source = 0;
    if (op.masked) {
        for (const uint32_t i : {0u, 3u}) {
            CodegenValue v = virbuild_walk_value_emit(e, arg[i]);
            int r = virbuild_walk_value_to_register(e, &v);
            source = mask;
            mask = virbuild_vector_load(e, wide, 8, r, 0);
            virbuild_tfree(e, r);
        }
    }
    uint32_t base = virbuild_register_read(e, rb, vir::Type::Ptr);
    uint32_t index = virbuild_vector_load(e, index_type, 8, ri, 0);
    const auto flags = static_cast<uint16_t>(op.code);
    vir::Op gather = vir::Op::X86Gather;
    if (mask)
        gather = vir::Op::X86GatherMask;
    uint32_t value =
        virbuild_insn_append(e, gather, wide, flags, index, base, mask);
    if (mask) {
        uint16_t blend = vir::VirInsnFlagDotBlend;
        if (flags & vir::VirInsnFlagGatherQwords)
            blend = vir::VirInsnFlagDotBlendPd;
        value = virbuild_insn_append(e, vir::Op::X86Dot, wide, blend, source,
                                     value, mask);
    }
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
static CodegenValue virbuild_x86_stencil(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;

    x64_x86_stencil_check(e, n);
    uint64_t result_size = 0;
    if (ast_type_kind(c, x->ty) != cc::AstTypeKind::Void)
        result_size =
            (codegen_type_size(c, x->ty) + 15) & ~static_cast<uint64_t>(15);
    uint64_t size = result_size;
    for (unsigned i = 0; i < count; i++)
        if (x64_x86_stencil_operand(e, n, i))
            size += (codegen_type_size(c, ast_node(c, arg[i])->ty) + 15) &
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
        cc::AstQualifiedType t = ast_node(c, arg[i])->ty;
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
    std::array<uint32_t, 5> words = {
        0, 1, vir_asm_descriptor(0, Rdi, codegen::A64AsmOperandRegister),
        integer, UINT32_MAX};
    std::array<uint32_t, 2> values = {1, value};
    virbuild_insn_append(
        e, vir::Op::Asm, vir::Type::Void, 0, codegen::VIR_ASM_STENCIL | n,
        virbuild_asm_operands_append(e, words.data(), values.data()), 0);
    if (!result_size)
        return codegen_value_constant(0);
    return virbuild_walk_lvalue_reload(e, &block, x->ty);
}

/* FLT_ROUNDS on x86-64: the x87 control word's RC (nearest, down, up, zero) as
   1, 3, 2, 0, as clang reads it.  Its fnstcw is the call n's code, as the
   builtins that are clang's code: an asm with the address in rdi */
uint32_t virbuild_x86_rounding_mode(CodegenContext *e, uint32_t n)
{
    CodegenLvalue word = {.kind = CodegenLvalueFrame,
                          .align = 2,
                          .offset = virbuild_walk_slot_temporary(e, 2, 2)};
    int address = virbuild_laddr(e, &word);
    uint32_t pointer = virbuild_register_read(e, address, vir::Type::Ptr);
    virbuild_tfree(e, address);
    const std::array<uint32_t, 5> words = {
        0, 1, vir_asm_descriptor(0, Rdi, codegen::A64AsmOperandRegister), 0, 0};
    const std::array<uint32_t, 2> values = {1, pointer};
    virbuild_insn_append(
        e, vir::Op::Asm, vir::Type::Void, 0, VIR_ASM_STENCIL | n,
        virbuild_asm_operands_append(e, words.data(), values.data()), 0);
    auto constant = [&](uint32_t value) {
        return virbuild_constant_integer(e, vir::Type::I32, value);
    };
    auto binary = [&](vir::Op op, uint32_t a, uint32_t b) {
        return virbuild_insn_append(e, op, vir::Type::I32, 0, a, b, 0);
    };
    uint32_t x = virbuild_insn_append(e, vir::Op::Load, vir::Type::I32,
                                      virbuild_memory_flags_make(2, 2, false),
                                      pointer, 0, 0);
    /* (twice RC: two bits a mode in 0x2d) */
    x = binary(vir::Op::And, binary(vir::Op::Lshr, x, constant(9)),
               constant(6));
    return binary(vir::Op::And, binary(vir::Op::Lshr, constant(0x2d), x),
                  constant(3));
}

/* __builtin_wasm_test_function_pointer_signature: an asm whose code is the call
   n's, which the lowering writes (arch/wasm/vir/inline-assembly.cpp) */
CodegenValue virbuild_wasm_function_test(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    CodegenValue pointer =
        virbuild_walk_value_emit(e, c->lists[ast_node(c, n)->b]);
    const uint32_t descriptor =
        vir_asm_descriptor(0, 0, codegen::A64AsmOperandRegister);
    const std::array<uint32_t, 6> words = {1, 1, descriptor, descriptor, 0, 0};
    const std::array<uint32_t, 2> values = {
        1, virbuild_walker_value_get(e, &pointer, vir::Type::Ptr)};

    if (pointer.kind == CodegenValueRegister)
        virbuild_tfree(e, pointer.register_number);
    const uint32_t made = virbuild_insn_append(
        e, vir::Op::Asm, vir::Type::I32, 0, VIR_ASM_STENCIL | n,
        virbuild_asm_operands_append(e, words.data(), values.data()), 0);
    const int result = virbuild_treg(e);
    virbuild_register_write(e, result, made);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)result);
}

/* one of clang's __builtin_wasm_ functions (WasmLaneOperations::builtin): a
   vector operand is the address of one, and so is a vector result */
CodegenValue virbuild_wasm_builtin(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    const uint32_t count = x->c - 1;
    const frontend::WasmBuiltin &row =
        frontend::wasm_builtins[static_cast<size_t>(
            c->ipool[ast_node(c, arg[count])->a])];
    std::array<gen::Value, 3> values{};
    std::array<uint8_t, 16> bytes{};
    uint32_t operands = 0;
    uint32_t choices = 0;

    if (row.feature && !(c->o->wasm_features & row.feature))
        codegen_fatal_report(e, x->loc, "'%s' needs target feature %s",
                             row.name, ::wasm::feature_name(row.feature));
    if (row.form == frontend::WasmBuiltinForm::Half)
        codegen_fatal_report(e, x->loc,
                             "'%s': vcc has no half-precision instructions",
                             row.name);
    for (uint32_t k = 0; k < count; k++) {
        const cc::AstQualifiedType type = ast_node(c, arg[k])->ty;
        cc::Value constant{};

        if (frontend::wasm_builtin_takes_constant(row, k)) {
            if (!cc::eval(c, arg[k], &constant) ||
                constant.kind != cc::ValueKind::Integer ||
                (row.form == frontend::WasmBuiltinForm::Throw &&
                 static_cast<uint64_t>(constant.i) >=
                     frontend::wasm_throw_instructions.size()))
                codegen_fatal_report(
                    e, x->loc, "argument to '%s' must be a constant integer",
                    row.name);
            bytes[choices++] = static_cast<uint8_t>(constant.i & 31);
            continue;
        }
        CodegenValue v = virbuild_walk_value_emit(e, arg[k]);
        vir::Type as = vir::Type::I32;
        if (codegen_type_is_vector(c, type)) {
            const int r = virbuild_walk_value_to_register(e, &v);
            as = vir::Type::I64x2;
            values[operands++] = {virbuild_vector_load(e, as, 8, r, 0), as};
            virbuild_tfree(e, r);
            continue;
        }
        if (codegen_type_is_float(c, type))
            as = virbuild_float_type(e, type);
        else if (codegen_type_is_pointer(c, type))
            as = vir::Type::Ptr;
        else if (codegen_type_is_externref(c, type))
            as = vir::Type::Externref;
        else if (codegen_type_size(c, type) == 8)
            as = vir::Type::I64;
        values[operands++] = {virbuild_walker_value_get(e, &v, as), as};
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
    }
    gen::Value made;
    virbuild_with_builder(e, [&](gen::FunctionBuilder &builder) {
        made = gen::WasmLaneOperations(builder).builtin(row, values.data(),
                                                        operands, bytes);
    });
    if (codegen_type_is_vector(c, x->ty)) {
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset = virbuild_walk_slot_temporary(e, 16, 16)};
        virbuild_vector_store(e, made.id, made.type, &d);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)virbuild_laddr(e, &d));
    }
    int result = 0;
    if (codegen_type_is_float(c, x->ty))
        result = virbuild_ftreg(e);
    else
        result = virbuild_treg(e);
    virbuild_register_write(e, result, made.id);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)result);
}

/* the BMI and LZCNT builtins of general registers, 4 or 8 bytes: the counts of
   zeros (the width for 0), pext, pdep and bzhi */
static bool virbuild_bits_builtin(CodegenContext *e, uint32_t n,
                                  CodegenValue *out)
{
    struct BitsBuiltin {
        const char *name;
        vir::Op op;
        const char *mnemonic = "";
    };
    static constexpr auto known = std::to_array<BitsBuiltin>({
        {.name = "ia32_lzcnt_u", .op = vir::Op::Clz},
        {.name = "ia32_tzcnt_u", .op = vir::Op::Ctz},
        {.name = "ia32_pext_", .op = vir::Op::X86, .mnemonic = "pext"},
        {.name = "ia32_pdep_", .op = vir::Op::X86, .mnemonic = "pdep"},
        {.name = "ia32_bzhi_", .op = vir::Op::X86, .mnemonic = "bzhi"},
    });
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || x->c < 2 || x->c > 3)
        return false;
    const uint32_t *argument = &c->lists[x->b];
    const uint32_t count = x->c - 1;
    const char *name = x64_x86_stencil_name(
        static_cast<unsigned>(c->ipool[ast_node(c, argument[count])->a]));
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    vir::Type type = vir::Type::I32;
    if (codegen_type_size(c, x->ty) == 8)
        type = vir::Type::I64;
    for (const BitsBuiltin &of : known) {
        /* (the counts have code without their instruction) */
        if (strncmp(name, of.name, strlen(of.name)) != 0 ||
            codegen_type_size(c, x->ty) < 4 ||
            (of.op == vir::Op::X86 &&
             !x64::x86_feature_has(cc::x86_features_get(c, fn),
                                   X86_FEATURE_BMI2)))
            continue;
        std::array<uint32_t, 2> value = {};
        for (uint32_t i = 0; i < count; i++) {
            CodegenValue v = virbuild_walk_value_emit(e, argument[i]);
            value[i] = virbuild_walker_value_get(e, &v, type);
            if (v.kind == CodegenValueRegister)
                virbuild_tfree(e, v.register_number);
        }
        uint32_t code = 0;
        if (of.op == vir::Op::X86)
            code = x64_x86_operator_code(of.mnemonic);
        const int result = virbuild_treg(e);
        virbuild_register_write(
            e, result,
            virbuild_insn_append(e, of.op, type, 0, value[0], value[1], code));
        *out = {.kind = CodegenValueRegister,
                .register_number = static_cast<uint8_t>(result)};
        return true;
    }
    return false;
}

/* a builtin that is one instruction on vector values: its result in a
   temporary, as the walker holds vectors */
CodegenValue virbuild_x86_instruction(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t code = 0;
    unsigned operands = 0;

    CodegenValue whole{};
    if (target_is_x64(c) && x->builtin_id() == cc::BuiltinId::X86Stencil &&
        x->c == 3 && !codegen_type_is_vector(c, x->ty) &&
        virbuild_wide_type(e, 32) != vir::Type::Void) {
        const uint32_t *arg = &c->lists[x->b];
        const char *name = x64_x86_stencil_name(
            static_cast<unsigned>(c->ipool[ast_node(c, arg[2])->a]));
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
    if (target_is_x64(c) && (virbuild_float_builtin(e, n, &whole) ||
                             virbuild_bits_builtin(e, n, &whole) ||
                             virbuild_mixed_builtin(e, n, &whole) ||
                             virbuild_load_builtin(e, n, &whole) ||
                             virbuild_mask_memory_builtin(e, n, &whole) ||
                             virbuild_gather_builtin(e, n, &whole)))
        return whole;
    int crossing = 0;
    if (target_is_x64(c))
        crossing = x64_x86_crossing_builtin(e, n);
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
    if (target_is_x64(c) && codegen_type_is_vector(c, x->ty) &&
        x64_x86_halved_code(e, n, &code, &count) &&
        (count || codegen_type_size(c, x->ty) >= 32)) {
        vir::Type wide = virbuild_wide_type(e, codegen_type_size(c, x->ty));

        /* (a 64-byte one the function cannot hold whole stays a stencil) */
        if (wide != vir::Type::Void || codegen_type_size(c, x->ty) <= 32)
            return virbuild_halved_builtin(e, n, code, count, wide);
    }

    /* vmovmskps of a whole ymm register */
    if (target_is_x64(c) && x->builtin_id() == cc::BuiltinId::X86Stencil &&
        x->c == 2 && !codegen_type_is_vector(c, x->ty) &&
        !strcmp(x64_x86_stencil_name(static_cast<unsigned>(
                    c->ipool[ast_node(c, c->lists[x->b + 1])->a])),
                "ia32_movmskps256") &&
        virbuild_wide_type(e, 32) != vir::Type::Void) {
        uint32_t movmsk = 0;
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
    if (target_is_x64(c) && !codegen_type_is_vector(c, x->ty) &&
        x64_x86_builtin_code(e, n, &code, &operands) && operands == 1) {
        const uint32_t *arg = &c->lists[x->b];
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty;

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
    if (x->builtin_id() == cc::BuiltinId::X86Stencil && x->c &&
        e->vir_builder->failure_detail[0] == 0) {
        /* (-fvir-stats names the builtin a function fails on) */
        const uint32_t *aa = &c->lists[x->b];
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail, "%s",
                 x64_x86_stencil_name(static_cast<unsigned>(
                     c->ipool[ast_node(c, aa[x->c - 1])->a])));
    }
    if (!target_is_x64(c))
        virbuild_fail(e, virbuild_failure(VirbuildFailureVectorOperation));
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
        cc::AstQualifiedType at = ast_node(c, arg[i])->ty;
        if (!codegen_type_is_vector(c, at) || codegen_type_size(c, at) != bytes)
            whole_registers = false;
    }
    if (!whole_registers && (x->builtin_id() == cc::BuiltinId::X86Stencil ||
                             x->builtin_id() == cc::BuiltinId::X86Instruction))
        return codegen::virbuild_x86_stencil(e, n);
    if (!whole_registers)
        virbuild_fail(e, virbuild_failure(VirbuildFailureVectorOperation));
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
CodegenValue virbuild_bigcvt(CodegenContext *e, CodegenValue v,
                             cc::AstQualifiedType from, cc::AstQualifiedType to)
{
    cc::Unit *c = e->compile_context;
    bool fb = codegen_type_is_bitint_big(c, from),
         tb = codegen_type_is_bitint_big(c, to);
    cc::AstTypeKind fk = ast_type_kind(c, from), tk = ast_type_kind(c, to);
    bool fw = fk == cc::AstTypeKind::Int128 || fk == cc::AstTypeKind::Uint128;
    bool tw = tk == cc::AstTypeKind::Int128 || tk == cc::AstTypeKind::Uint128;
    if (tk == cc::AstTypeKind::Void) {
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
        return codegen_value_constant(0);
    }
    if (codegen_type_is_float(c, from) || codegen_type_is_float(c, to))
        virbuild_fail(e, virbuild_failure(VirbuildFailureBitPreciseInteger));
    std::array<uint32_t, VIRBUILD_BIG_WORDS_MAX> w;
    unsigned src = 0;
    bool sign = virbuild_walk_type_is_signed(c, from);
    if (fb) {
        src = virbuild_big_word_count(e, from);
        virbuild_big_words(e, v, src, w.data());
    } else if (fw || codegen_type_is_wide(c, from)) {
        src = 2;
        virbuild_wide_unpack(e, v, w.data());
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
        return virbuild_big_pack(e, to, w.data());
    }
    if (tw || codegen_type_is_wide(c, to))
        return virbuild_wide_pack(e, w[0], w[1]);
    int q = virbuild_treg(e);
    if (tk == cc::AstTypeKind::Bool) {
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
                                         const uint32_t *x, const uint32_t *y)
{
    int helper = 0;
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
    auto words = std::to_array<uint32_t>({x[0], x[1], y[0], y[1]});
    cc::AstQualifiedType ty = codegen_type_primitive(
        sgn ? cc::AstTypeKind::Int128 : cc::AstTypeKind::Uint128);
    return virbuild_wide_helper_call(e, helper, ty, ty, 2, words.data());
}

/* a 128-bit value (its words x) shifted by the constant count, 0 to 127 */
static CodegenValue virbuild_wide_shift_constant(CodegenContext *e, bool left,
                                                 bool sgn, const uint32_t *x,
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
        uint32_t high_part = shifted(vir::Op::Shl, x[1], count);
        uint32_t carried = shifted(vir::Op::Lshr, x[0], 64 - count);

        hi = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, high_part,
                                  carried, 0);
    } else if (count) {
        uint32_t low_part = shifted(vir::Op::Lshr, x[0], count);
        uint32_t carried = shifted(vir::Op::Shl, x[1], 64 - count);

        lo = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, low_part,
                                  carried, 0);
        hi = shifted(right, x[1], count);
    }
    return virbuild_wide_pack(e, lo, hi);
}

CodegenValue virbuild_wbin(CodegenContext *e, int op, bool sgn, CodegenValue a,
                           CodegenValue b)
{
    std::array<uint32_t, 2> x;
    std::array<uint32_t, 2> y;
    uint32_t lo = 0;
    uint32_t hi = 0;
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
        uint32_t src = 0;
        if (left) {
            src = x[0];
        } else {
            src = x[1];
        }
        vir::Op shift{};
        if (left) {
            shift = vir::Op::Shl;
        } else if (sgn) {
            shift = vir::Op::Ashr;
        } else {
            shift = vir::Op::Lshr;
        }
        uint32_t outer =
            virbuild_insn_append(e, shift, vir::Type::I64, 0, src, k, 0);
        vir::Op selected{};
        if (left) {
            selected = vir::Op::Lshr;
        } else {
            selected = vir::Op::Shl;
        }
        uint32_t cross =
            virbuild_insn_append(e, selected, vir::Type::I64, 0, src, rev, 0);
        cross = virbuild_insn_append(e, vir::Op::Select, vir::Type::I64, 0, nz,
                                     cross, zero);
        vir::Op selected_2{};
        if (left) {
            selected_2 = vir::Op::Shl;
        } else {
            selected_2 = vir::Op::Lshr;
        }
        uint32_t selected_3 = 0;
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
        uint32_t fill = 0;
        if (!left && sgn) {
            fill = virbuild_insn_append(e, vir::Op::Ashr, vir::Type::I64, 0,
                                        src, mask, 0);
        } else {
            fill = zero;
        }
        outer = virbuild_insn_append(e, vir::Op::Select, vir::Type::I64, 0,
                                     small, outer, fill);
        uint32_t selected_4 = 0;
        if (left) {
            selected_4 = outer;
        } else {
            selected_4 = inner;
        }
        uint32_t selected_5 = 0;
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
    vir::Op opcode{};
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
        virbuild_fail(e, virbuild_failure(VirbuildFailureWideInteger));
    }
    lo = virbuild_insn_append(e, opcode, vir::Type::I64, 0, x[0], y[0], 0);
    hi = virbuild_insn_append(e, opcode, vir::Type::I64, 0, x[1], y[1], 0);
    if (opcode == vir::Op::Add || opcode == vir::Op::Sub) {
        uint32_t selected_6 = 0;
        if (opcode == vir::Op::Add) {
            selected_6 = lo;
        } else {
            selected_6 = x[0];
        }
        uint32_t selected_7 = 0;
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

CodegenValue virbuild_wun(CodegenContext *e, int op, CodegenValue a)
{
    if (op == lex::LexTokenMinus)
        return virbuild_wbin(e, lex::LexTokenMinus, false,
                             codegen_value_constant(0), a);
    if (op == lex::LexTokenTilde)
        return virbuild_wbin(e, lex::LexTokenCaret, false, a,
                             codegen_value_constant(-1));
    virbuild_fail(e, virbuild_failure(VirbuildFailureWideInteger));
}
CodegenValue virbuild_wcmp(CodegenContext *e, int op, bool sgn, CodegenValue a,
                           CodegenValue b)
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
    cc::Unit *c = e->compile_context;
    bool single =
        ast_type_kind(c, to_wide ? from : to) == cc::AstTypeKind::Float;
    bool sign =
        ast_type_kind(c, to_wide ? to : from) == cc::AstTypeKind::Int128;
    int helper = 0;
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

    std::array<uint32_t, 2> words;
    if (to_wide) {
        vir::Type selected{};
        if (single) {
            selected = vir::Type::F32;
        } else {
            selected = vir::Type::F64;
        }
        words[0] = virbuild_walker_value_get(e, &v, selected);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
    } else {
        virbuild_wide_unpack(e, v, words.data());
    }
    return virbuild_wide_helper_call(e, helper, to, from, 1, words.data());
}

CodegenValue virbuild_wcvt(CodegenContext *e, CodegenValue v,
                           cc::AstQualifiedType from, cc::AstQualifiedType to)
{
    cc::Unit *c = e->compile_context;
    bool fw = ast_type_kind(c, from) == cc::AstTypeKind::Int128 ||
              ast_type_kind(c, from) == cc::AstTypeKind::Uint128;
    bool tw = ast_type_kind(c, to) == cc::AstTypeKind::Int128 ||
              ast_type_kind(c, to) == cc::AstTypeKind::Uint128;
    if (fw && tw)
        return v;
    cc::AstQualifiedType other_type = from;
    if (fw)
        other_type = to;
    cc::AstTypeKind other = ast_type_kind(c, other_type);
    if ((fw || tw) &&
        (other == cc::AstTypeKind::Float || other == cc::AstTypeKind::Double ||
         (other == cc::AstTypeKind::LongDouble && /* (Apple's and MSVC's) */
          codegen_type_size(c, other_type) == 8)))
        return virbuild_wide_float_convert(e, v, from, to, tw);
    if ((fw || tw) && other == cc::AstTypeKind::LongDouble && target_is_x64(c))
        return codegen::virbuild_soft_cvt(e, v, from, to); /* (x87) */
    if ((fw || tw) &&
        (other == cc::AstTypeKind::Float128 ||
         (other == cc::AstTypeKind::LongDouble && !target_is_x64(c))))
        return codegen::virbuild_quad_wide_convert(e, v, from, to);
    if (codegen_type_is_float(c, from) || codegen_type_is_float(c, to) ||
        (!fw && !tw))
        virbuild_fail(e, virbuild_failure(VirbuildFailureWideInteger));
    if (tw) {
        int q = virbuild_toreg(e, &v);
        bool sign = virbuild_walk_type_is_signed(c, from);
        if (virbuild_walk_type_size(c, from) < 8)
            virbuild_ext(e, q, virbuild_walk_type_size(c, from), sign);
        uint32_t lo = virbuild_register_read(e, q, vir::Type::I64);
        uint32_t hi = 0;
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
    std::array<uint32_t, 2> w;
    virbuild_wide_unpack(e, v, w.data());
    int q = virbuild_treg(e);
    if (ast_type_kind(c, to) == cc::AstTypeKind::Bool) {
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

vir::Type virbuild_float_type(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::AstTypeKind k = ast_type_kind(e->compile_context, t);

    if (k == cc::AstTypeKind::Float)
        return vir::Type::F32;
    if (k == cc::AstTypeKind::Double ||
        (k == cc::AstTypeKind::LongDouble &&
         codegen_type_size(e->compile_context, t) == 8))
        return vir::Type::F64;
    virbuild_fail(e, virbuild_failure(VirbuildFailureUnsupportedFloatingType));
}

static int virbuild_float_result_register(CodegenContext *e,
                                          const CodegenValue *a,
                                          const CodegenValue *b)
{
    int r = 0;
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

CodegenValue virbuild_fconst(CodegenContext *e, uint64_t bits, int size)
{
    if (size == 2)
        return codegen::virbuild_soft_fconst(e, bits);
    int r = virbuild_ftreg(e);

    uint32_t selected = 0;
    if (size == 4) {
        selected = 0;
    } else {
        selected = static_cast<uint32_t>(bits >> 32);
    }
    vir::Type selected_2{};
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

/* the source being lowered may fuse a * b + c: -ffp-contract, and #pragma STDC FP_CONTRACT in
   the function it is from (the copy's, where the walker inlines) */
static bool virbuild_contraction_is_allowed(const CodegenContext *e)
{
    uint32_t function = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        function = e->walk_state->inline_call->function;
    uint8_t flags = codegen_body_flags(e->compile_context, function);

    if (flags & cc::AstBodyFlagNoContraction)
        return false;
    return (flags & cc::AstBodyFlagContraction) ||
           !e->compile_context->o->no_fp_contract;
}

/* the function's target has a fused multiply-add: arm64's fmadd, x86-64's FMA */
static bool virbuild_target_fuses(CodegenContext *e)
{
    if (e->compile_context->o->target <= pp::PpDarwin)
        return true;
    return e->vir_builder->f.target == vir::Target::X8664linux &&
           x64::x86_feature_has(
               cc::x86_features_get(e->compile_context,
                                    e->walk_state->function_symbol),
               X86_FEATURE_FMA);
}

/* v is known without running the program, as clang folds it: a constant, or a conversion or arithmetic
   of constants, depth deep */
static bool virbuild_float_is_constant(const vir::Function &f, uint32_t v,
                                       uint32_t depth)
{
    const vir::Insn &in = f.insns[v];

    switch (in.op) {
    case vir::Op::Fconst:
    case vir::Op::Iconst:
        return true;
    case vir::Op::Fneg:
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
    case vir::Op::S2f:
    case vir::Op::U2f:
    case vir::Op::Ext:
    case vir::Op::Trunc:
        return depth && virbuild_float_is_constant(f, in.a, depth - 1);
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        return depth && virbuild_float_is_constant(f, in.a, depth - 1) &&
               virbuild_float_is_constant(f, in.b, depth - 1);
    default:
        return false;
    }
}

/* a is the product an expression just made (in its name still), or that negated: the fmul, else 0.
 * *fl: VIR_INSN_FLAG_NEGP when negated. */
static uint32_t virbuild_float_product(CodegenContext *e, const CodegenValue *a,
                                       uint32_t x, vir::Type ty, uint32_t *fl)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t m = x;

    *fl = 0;
    if (!virbuild_contraction_is_allowed(e) || !virbuild_target_fuses(e) ||
        a->kind != CodegenValueRegister ||
        a->register_number < VIRBUILD_FLOAT_REGISTER_FIRST ||
        context->float_products[a->register_number -
                                VIRBUILD_FLOAT_REGISTER_FIRST] != x ||
        !x)
        return 0;
    if (context->f.insns[m].op == vir::Op::Fneg)
        *fl |= vir::VirInsnFlagNegp, m = context->f.insns[m].a;
    if (context->f.insns[m].op != vir::Op::Fmul ||
        context->f.insns[m].type != ty)
        return 0;
    /* (a constant product is rounded on its own) */
    if (virbuild_float_is_constant(context->f, m, 8))
        return 0;
    return m;
}

/* value is that of ({ ...; a * b; }), a temporary's in clang: a sum outside is not fused with it */
void virbuild_product_forget(CodegenContext *e, const CodegenValue &value)
{
    if (value.kind == CodegenValueRegister &&
        value.register_number >= VIRBUILD_FLOAT_REGISTER_FIRST)
        e->vir_builder->float_products[value.register_number -
                                       VIRBUILD_FLOAT_REGISTER_FIRST] = 0;
}

CodegenValue virbuild_fbin(CodegenContext *e, int op, cc::AstQualifiedType t,
                           CodegenValue a, CodegenValue b)
{
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fbin(e, op, t, a, b);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty),
             y = virbuild_walker_value_get(e, &b, ty);
    int r = virbuild_float_result_register(e, &a, &b);
    vir::Op vop{};
    if (op == lex::LexTokenPlus) {
        vop = vir::Op::Fadd;
    } else if (op == lex::LexTokenMinus) {
        vop = vir::Op::Fsub;
    } else if (op == lex::LexTokenStar) {
        vop = vir::Op::Fmul;
    } else {
        vop = vir::Op::Fdiv;
    }
    uint32_t v = 0, m = 0, fl = 0;
    bool left = true;

    if (vop <= vir::Op::Fsub &&
        !(m = virbuild_float_product(e, &a, x, ty, &fl)))
        left = false, m = virbuild_float_product(e, &b, y, ty, &fl);
    if (m) {
        /* a product this expression made, added or subtracted: one fused operation, as clang's
		 * -ffp-contract=on (the left operand first; the product itself goes when nothing else reads it) */
        const vir::Insn *insn = e->vir_builder->f.insns;
        uint32_t pa = insn[m].a, pb = insn[m].b, c = x;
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
        if (insn[pa].op == vir::Op::Fneg)
            fl ^= vir::VirInsnFlagNegp, pa = insn[pa].a;
        if (insn[pb].op == vir::Op::Fneg)
            fl ^= vir::VirInsnFlagNegp, pb = insn[pb].a;
        if (insn[c].op == vir::Op::Fneg)
            fl ^= vir::VirInsnFlagNegc, c = insn[c].a;
        fl |= vir::VirInsnFlagContracted;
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

CodegenValue virbuild_fabs(CodegenContext *e, cc::AstQualifiedType t,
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

CodegenValue virbuild_fneg(CodegenContext *e, cc::AstQualifiedType t,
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
        e->vir_builder->f.insns[x].op == vir::Op::Fmul;
    uint32_t v = virbuild_insn_append(e, vir::Op::Fneg, ty, 0, x, 0, 0);

    virbuild_register_write(e, r, v);
    if (prod)
        e->vir_builder->float_products[r - VIRBUILD_FLOAT_REGISTER_FIRST] = v;
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

CodegenValue virbuild_fsqrt(CodegenContext *e, cc::AstQualifiedType t,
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
CodegenValue virbuild_root4(CodegenContext *e, CodegenValue a)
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
CodegenValue virbuild_pcmpstr(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    X86Features features = cc::x86_features_get(c, fn);

    if (x->builtin_id() == cc::BuiltinId::X86Crc32 &&
        x64::x86_feature_has(features, X86_FEATURE_CRC32)) {
        int size = virbuild_walk_type_size(c, ast_node(c, arg[1])->ty);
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
            virbuild_insn_append(e, vir::Op::Crc32c64, vir::Type::I64,
                                 static_cast<uint32_t>(std::countr_zero(
                                     static_cast<unsigned>(size))),
                                 seed, bytes, 0));
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = static_cast<uint8_t>(r));
    }
    uint32_t greater = 0;
    if (x->builtin_id() == cc::BuiltinId::X86Blendvb &&
        x64::x86_feature_has(features, X86_FEATURE_SSE41) &&
        codegen::x64_x86_operator_code("pcmpgtb", &greater)) {
        std::array<int, 3> r;
        std::array<uint32_t, 3> v;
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
    virbuild_fail(e, virbuild_failure(VirbuildFailureStringCompare));
}

bool virbuild_reads_floating_environment(const CodegenContext *e)
{
    return e->unit->options->fp_environment ||
           e->compile_context->floating_environment ||
           (e->vir_builder->f.flags & vir::VirFunctionFlagFenv);
}

CodegenValue virbuild_fcmp(CodegenContext *e, int op, cc::AstQualifiedType t,
                           CodegenValue a, CodegenValue b)
{
    const bool signals =
        !(op & WalkFloatCompareQuiet) && virbuild_reads_floating_environment(e);
    op &= ~WalkFloatCompareQuiet;
    if (codegen::virbuild_type_is_soft_float(e, t))
        return codegen::virbuild_soft_fcmp(e, op, t, a, b);
    vir::Type ty = virbuild_float_type(e, t);
    uint32_t x = virbuild_walker_value_get(e, &a, ty),
             y = virbuild_walker_value_get(e, &b, ty), cc = 0;
    int r = 0;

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
        virbuild_fail(
            e, virbuild_failure(VirbuildFailureUnsupportedFloatComparison));
    }
    if (a.kind == CodegenValueRegister)
        virbuild_tfree(e, a.register_number);
    if (b.kind == CodegenValueRegister)
        virbuild_tfree(e, b.register_number);
    /* (IEEE 754, 5.11: the operators for an order are signaling) */
    uint32_t flags = cc;
    if (signals && cc >= 2 && cc <= 5)
        flags |= vir::VirInsnFlagSignals;
    r = virbuild_treg(e);
    virbuild_register_write(
        e, r,
        virbuild_insn_append(e, vir::Op::Fcmp, vir::Type::I32, flags, x, y, 0));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

CodegenValue virbuild_cvt(CodegenContext *e, CodegenValue v,
                          cc::AstQualifiedType from, cc::AstQualifiedType to)
{
    if (codegen::virbuild_type_is_soft_float(e, from) ||
        codegen::virbuild_type_is_soft_float(e, to))
        return codegen::virbuild_soft_cvt(e, v, from, to);
    cc::Unit *c = e->compile_context;
    bool ff = codegen_type_is_float(c, from), tf = codegen_type_is_float(c, to);
    int fs = virbuild_walk_type_size(c, from),
        ts = virbuild_walk_type_size(c, to);
    uint32_t x = 0;
    int r = 0;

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

        vir::Type selected{};
        if (fs == 8 || fs < 4 || sg) {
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
        vir::Op selected_2{};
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
            /* named steps: the order of a call's arguments is the compiler's choice */
            uint32_t shifted = virbuild_insn_append(
                e, vir::Op::Lshr, vir::Type::I64, 0, x, one, 0);
            uint32_t low_bit = virbuild_insn_append(
                e, vir::Op::And, vir::Type::I64, 0, x, one, 0);
            uint32_t half = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64,
                                                 0, shifted, low_bit, 0);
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
    if (ast_type_kind(c, to) == cc::AstTypeKind::Bool) {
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
        vir::Op selected_3{};
        if (sg) {
            selected_3 = vir::Op::F2s;
        } else {
            selected_3 = vir::Op::F2u;
        }
        if (target_is_x64(c) && !sg && it == vir::Type::I64) {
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

CodegenValue virbuild_fbits(CodegenContext *e, CodegenValue v, int size)
{
    vir::Type selected{};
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
    int r = 0;

    if (v.kind == CodegenValueRegister)
        virbuild_tfree(e, v.register_number);
    r = virbuild_treg(e);
    vir::Type selected_2{};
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
} // namespace codegen

} // extern "C++"
