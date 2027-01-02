/* The floating types VIR has no type of (SPEC-vir.md 7.6): IEEE binary128
 * (long double on arm64 Linux, __float128), whose value is the walker's
 * 16-byte object and whose arithmetic is the runtime's (__addtf3, ...),
 * x86-64's x87 long double, a 16-byte object too, whose arithmetic is VIR's
 * x87 instruction on the objects' addresses, and
 * the halves (_Float16, __bf16), an i32 with the bits in its low 16 (the rest
 * zero), whose arithmetic is float's: converted, computed, rounded back, as
 * clang does without FEAT_FP16. */
module;

#include <math.h>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <utility>
#include "common/literal.h"

module codegen;

import :internal;
import :walk;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{
enum class SoftKind : uint8_t {
    SoftNone,   /* float or double: VIR's own */
    SoftQuad,   /* IEEE binary128 */
    SoftHalf,   /* _Float16 */
    SoftBfloat, /* __bf16 */
    SoftX87,    /* x86-64's long double: 80 bits in a 16-byte object */
};
using enum SoftKind;

SoftKind soft_kind_of(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    cc::AstTypeKind k = ast_type_kind(c, t);

    if (k == cc::AstTypeKind::Float16)
        return SoftHalf;
    if (k == cc::AstTypeKind::Bfloat16)
        return SoftBfloat;
    if (k == cc::AstTypeKind::LongDouble && target_is_x64(c) &&
        codegen_type_size(c, t) == 16)
        return SoftX87;
    if (k == cc::AstTypeKind::Float128 ||
        (k == cc::AstTypeKind::LongDouble && !target_is_x64(c) &&
         codegen_type_size(c, t) == 16))
        return SoftQuad;
    return SoftNone;
}

cc::AstQualifiedType primitive(cc::AstTypeKind k)
{
    return codegen_type_primitive(k);
}

CodegenValue register_value(int r)
{
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = static_cast<uint8_t>(r));
}

void value_free(CodegenContext *e, const CodegenValue *v)
{
    if (v->kind == CodegenValueRegister)
        virbuild_tfree(e, v->register_number);
}

/* x in a new float name (the walker's names of float values hold halves too) */
CodegenValue float_name(CodegenContext *e, uint32_t x)
{
    int r = virbuild_ftreg(e);

    virbuild_register_write(e, r, x);
    return register_value(r);
}

CodegenValue integer_name(CodegenContext *e, uint32_t x)
{
    int r = virbuild_treg(e);

    virbuild_register_write(e, r, x);
    return register_value(r);
}

/* ---- binary128 ---- */

/* the binary128 object at v's address, as an i64x2 */
uint32_t quad_get(CodegenContext *e, CodegenValue *v)
{
    int q = virbuild_toreg(e, v);
    uint32_t x = virbuild_vector_load(e, vir::Type::I64x2, 8, q, 0);

    virbuild_tfree(e, q);
    return x;
}

/* x, an i64x2, in a new 16-byte object: its address */
CodegenValue quad_object(CodegenContext *e, uint32_t x)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};

    virbuild_vector_store(e, x, vir::Type::I64x2, &at);
    return register_value(virbuild_laddr(e, &at));
}

/* the binary128 constant q in a new 16-byte object: its address (a constant
   conversion folded, as the direct emitter and clang) */
CodegenValue quad_constant(CodegenContext *e, U128 q)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};

    for (int half = 0; half < 2; half++) {
        CodegenValue w = codegen_value_constant(static_cast<I128>(
            static_cast<int64_t>(static_cast<uint64_t>(q >> (64 * half)))));
        int r = virbuild_toreg(e, &w);
        CodegenLvalue part = at;

        codegen_lvalue_advance(&part, static_cast<uint64_t>(8 * half));
        virbuild_store(e, r, &part, 8);
        virbuild_tfree(e, r);
    }
    return register_value(virbuild_laddr(e, &at));
}

uint32_t quad_call(CodegenContext *e, int helper, cc::AstQualifiedType rt,
                   cc::AstQualifiedType t0, uint32_t x0)
{
    return codegen::virbuild_helper_call(e, helper, rt, &t0, &x0, 1);
}

cc::AstQualifiedType quad_type()
{
    return primitive(cc::AstTypeKind::Float128);
}

/* the high word of a binary128 object with its sign bit changed (and: clear,
   else flip), in a new object (x87: the sign is bit 15 of that word) */
CodegenValue quad_sign(CodegenContext *e, CodegenValue a, bool clear,
                       uint64_t sign = UINT64_C(1) << 63)
{
    int q = virbuild_toreg(e, &a);
    CodegenLvalue lo = {.kind = CodegenLvalueRegister,
                        .register_number = static_cast<uint8_t>(q),
                        .align = 8},
                  hi = lo;
    CodegenLvalue to = {.kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};
    int w = virbuild_treg(e);

    hi.offset = 8;
    virbuild_load(e, w, &lo, 8, false);
    virbuild_store(e, w, &to, 8);
    virbuild_load(e, w, &hi, 8, false);
    uint32_t x = virbuild_register_read(e, w, vir::Type::I64);
    if (clear) {
        x = virbuild_insn_append(
            e, vir::Op::And, vir::Type::I64, 0, x,
            virbuild_constant_integer(e, vir::Type::I64,
                                      static_cast<int64_t>(~sign)),
            0);
    } else {
        x = virbuild_insn_append(
            e, vir::Op::Xor, vir::Type::I64, 0, x,
            virbuild_constant_integer(e, vir::Type::I64,
                                      static_cast<int64_t>(sign)),
            0);
    }
    virbuild_register_write(e, w, x);
    codegen_lvalue_advance(&to, 8);
    virbuild_store(e, w, &to, 8);
    to.offset -= 8;
    virbuild_tfree(e, w);
    virbuild_tfree(e, q);
    return register_value(virbuild_laddr(e, &to));
}

/* a helper's int result r compared with 0 as cc (an icmp condition) */
uint32_t helper_result_test(CodegenContext *e, uint32_t r, int op)
{
    r = virbuild_value_convert(e, r, vir::Type::I32);
    return virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                virbuild_integer_condition_code(op, true), r,
                                virbuild_constant_integer(e, vir::Type::I32, 0),
                                0);
}

/* x op y on binary128 values as 0 or 1 (false when unordered, but for !=) */
uint32_t quad_compare(CodegenContext *e, int op, uint32_t x, uint32_t y)
{
    std::array<cc::AstQualifiedType, 2> types = {quad_type(), quad_type()};
    std::array<uint32_t, 2> values = {x, y};
    cc::AstQualifiedType it = primitive(cc::AstTypeKind::Int);
    int helper = 0, test = 0;

    switch (op) {
    case lex::LexTokenEqualEqual:
        helper = CodegenLibraryEqtf2, test = lex::LexTokenEqualEqual;
        break;
    case lex::LexTokenExclamationEqual:
        helper = CodegenLibraryNetf2, test = lex::LexTokenExclamationEqual;
        break;
    case lex::LexTokenLess:
        helper = CodegenLibraryLttf2, test = lex::LexTokenLess;
        break;
    case lex::LexTokenLessEqual:
        helper = CodegenLibraryLetf2, test = lex::LexTokenLessEqual;
        break;
    case lex::LexTokenGreater:
        helper = CodegenLibraryGttf2, test = lex::LexTokenGreater;
        break;
    case lex::LexTokenGreaterEqual:
        helper = CodegenLibraryGetf2, test = lex::LexTokenGreaterEqual;
        break;
    case WalkFloatCompareUnordered:
        helper = CodegenLibraryUnordtf2, test = lex::LexTokenExclamationEqual;
        break;
    case WalkFloatCompareOrderedNotEqual: {
        /* both ordered inequalities are false for NaN */
        uint32_t lt = quad_compare(e, lex::LexTokenLess, x, y);
        uint32_t gt = quad_compare(e, lex::LexTokenGreater, x, y);
        return virbuild_insn_append(e, vir::Op::Or, vir::Type::I32, 0, lt, gt,
                                    0);
    }
    default:
        virbuild_fail(
            e, virbuild_failure(VirbuildFailureUnsupportedFloatComparison));
    }
    return helper_result_test(e,
                              codegen::virbuild_helper_call(e, helper, it,
                                                            types.data(),
                                                            values.data(), 2),
                              test);
}

/* ---- halves ---- */

uint32_t half_get(CodegenContext *e, CodegenValue *v)
{
    uint32_t x = virbuild_walker_value_get(e, v, vir::Type::I32);

    value_free(e, v);
    return x;
}

/* the low 16 bits of x (an i32) */
uint32_t half_bits(CodegenContext *e, uint32_t x)
{
    return virbuild_insn_append(
        e, vir::Op::And, vir::Type::I32, 0, x,
        virbuild_constant_integer(e, vir::Type::I32, 0xffff), 0);
}

/* a half helper's argument or result: its bits in an f32's */
uint32_t half_as_float_bits(CodegenContext *e, uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F32, 0, x, 0,
                                0);
}
uint32_t half_from_float_bits(CodegenContext *e, uint32_t x)
{
    return half_bits(e, virbuild_insn_append(e, vir::Op::Bitcast,
                                             vir::Type::I32, 0, x, 0, 0));
}

vir::Type float_type_of(cc::AstTypeKind k)
{
    if (k == cc::AstTypeKind::Float)
        return vir::Type::F32;
    return vir::Type::F64;
}

/* the half x (kind s) exactly as a float of VIR type ty */
uint32_t half_extend(CodegenContext *e, SoftKind s, uint32_t x, vir::Type ty)
{
    if (s == SoftBfloat) { /* its bits are a float's high half */
        x = virbuild_insn_append(
            e, vir::Op::Shl, vir::Type::I32, 0, x,
            virbuild_constant_integer(e, vir::Type::I32, 16), 0);
        x = virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F32, 0, x, 0,
                                 0);
    } else if (target_is_x64(e->compile_context)) {
        cc::AstQualifiedType t = primitive(cc::AstTypeKind::Float16);
        uint32_t b = half_as_float_bits(e, x);
        x = codegen::virbuild_helper_call(e, CodegenLibraryExtendhfsf2,
                                          primitive(cc::AstTypeKind::Float), &t,
                                          &b, 1);
    } else {
        return virbuild_insn_append(e, vir::Op::Hext, ty, 0, x, 0, 0);
    }
    if (ty == vir::Type::F64)
        x = virbuild_insn_append(e, vir::Op::Fext, vir::Type::F64, 0, x, 0, 0);
    return x;
}

/* the float x (VIR type ty) rounded to a half of kind s */
uint32_t half_round(CodegenContext *e, SoftKind s, uint32_t x, vir::Type ty)
{
    cc::AstQualifiedType t = primitive(cc::AstTypeKind::Float);
    if (ty == vir::Type::F64)
        t = primitive(cc::AstTypeKind::Double);
    if (s == SoftHalf && !target_is_x64(e->compile_context))
        return virbuild_insn_append(e, vir::Op::Htrunc, vir::Type::I32, 0, x, 0,
                                    0);
    int helper = 0;
    cc::AstQualifiedType rt = 0;
    if (s == SoftHalf) {
        rt = primitive(cc::AstTypeKind::Float16);
        if (ty == vir::Type::F64) {
            helper = CodegenLibraryTruncdfhf2;
        } else {
            helper = CodegenLibraryTruncsfhf2;
        }
    } else {
        rt = primitive(cc::AstTypeKind::Bfloat16);
        if (ty == vir::Type::F64) {
            helper = CodegenLibraryTruncdfbf2;
        } else {
            helper = CodegenLibraryTruncsfbf2;
        }
    }
    return half_from_float_bits(
        e, codegen::virbuild_helper_call(e, helper, rt, &t, &x, 1));
}

/* a binary128 value rounded to a half of kind s */
uint32_t half_from_quad(CodegenContext *e, SoftKind s, uint32_t x)
{
    int helper = CodegenLibraryTrunctfbf2;
    cc::AstQualifiedType rt = primitive(cc::AstTypeKind::Bfloat16);
    if (s == SoftHalf) {
        helper = CodegenLibraryTrunctfhf2;
        rt = primitive(cc::AstTypeKind::Float16);
    }
    return half_from_float_bits(e, quad_call(e, helper, rt, quad_type(), x));
}

/* ---- x87 long double (x86-64) ---- */

/* fcmp's condition of a comparison (SPEC-vir.md 7.3) */
uint32_t float_condition(CodegenContext *e, int op)
{
    switch (op) {
    case lex::LexTokenEqualEqual:
        return 0;
    case lex::LexTokenExclamationEqual:
        return 1;
    case lex::LexTokenLess:
        return 2;
    case lex::LexTokenLessEqual:
        return 3;
    case lex::LexTokenGreater:
        return 4;
    case lex::LexTokenGreaterEqual:
        return 5;
    case WalkFloatCompareUnordered:
        return 6;
    case WalkFloatCompareOrderedNotEqual:
        return 7;
    default:
        virbuild_fail(
            e, virbuild_failure(VirbuildFailureUnsupportedFloatComparison));
    }
}

/* a new 16-byte object: its address in a new name */
int x87_object_new(CodegenContext *e)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};
    return virbuild_laddr(e, &at);
}

uint32_t address_of(CodegenContext *e, int r)
{
    return virbuild_register_read(e, r, vir::Type::Ptr);
}

uint32_t x87_insn(CodegenContext *e, vir::Type type, uint32_t a, uint32_t b,
                  uint32_t code)
{
    return virbuild_insn_append(e, vir::Op::X87, type, 0, a, b, code);
}

/* the x87 value 2^n (n 63 or 64) in a new object: its address */
CodegenValue x87_power_of_two(CodegenContext *e, int n)
{
    return quad_constant(e, static_cast<U128>(0x3fff + n) << 64 |
                                (UINT64_C(1) << 63));
}

/* a op b, in a new object */
CodegenValue x87_binary(CodegenContext *e, uint32_t code, CodegenValue a,
                        CodegenValue b)
{
    int ra = virbuild_toreg(e, &a), rb = virbuild_toreg(e, &b),
        rd = x87_object_new(e);

    virbuild_copy(e, rd, ra, 16);
    x87_insn(e, vir::Type::Void, address_of(e, rd), address_of(e, rb), code);
    virbuild_tfree(e, ra);
    virbuild_tfree(e, rb);
    return register_value(rd);
}

CodegenValue x87_unary(CodegenContext *e, uint32_t code, CodegenValue a)
{
    int ra = virbuild_toreg(e, &a), rd = x87_object_new(e);

    x87_insn(e, vir::Type::Void, address_of(e, rd), address_of(e, ra), code);
    virbuild_tfree(e, ra);
    return register_value(rd);
}

/* an x87 value to float or double (ty), an integer (an i64, truncated
   toward zero, signed) or a comparison: the instruction's result */
uint32_t x87_result(CodegenContext *e, uint32_t code, vir::Type ty,
                    CodegenValue a, CodegenValue *b)
{
    int ra = virbuild_toreg(e, &a), rb = 0;
    if (b)
        rb = virbuild_toreg(e, b);
    else
        rb = x87_object_new(e); /* (scratch) */
    uint32_t x = x87_insn(e, ty, address_of(e, ra), address_of(e, rb), code);
    virbuild_tfree(e, ra);
    virbuild_tfree(e, rb);
    return x;
}

/* an unsigned 64-bit integer from an x87 value: from 2^63 up less 2^63,
   the top bit set after (as the direct emitter) */
uint32_t x87_to_unsigned(CodegenContext *e, CodegenValue a)
{
    int ra = virbuild_toreg(e, &a);
    CodegenValue bias = x87_power_of_two(e, 63);
    int rbias = virbuild_toreg(e, &bias), rless = x87_object_new(e),
        scratch = x87_object_new(e);
    uint32_t pa = address_of(e, ra);
    uint32_t big = x87_insn(e, vir::Type::I32, pa, address_of(e, rbias),
                            vir::x87_operand(vir::X87Op::Compare, 5u));

    virbuild_copy(e, rless, ra, 16);
    x87_insn(e, vir::Type::Void, address_of(e, rless), address_of(e, rbias),
             vir::x87_operand(vir::X87Op::Subtract));
    uint32_t from = virbuild_insn_append(e, vir::Op::Select, vir::Type::Ptr, 0,
                                         big, address_of(e, rless), pa);
    uint32_t x = x87_insn(e, vir::Type::I64, from, address_of(e, scratch),
                          vir::x87_operand(vir::X87Op::ToInt, 8u));
    uint32_t top = virbuild_insn_append(
        e, vir::Op::Shl, vir::Type::I64, 0,
        virbuild_value_convert(e, big, vir::Type::I64),
        virbuild_constant_integer(e, vir::Type::I64, 63), 0);
    virbuild_tfree(e, ra);
    virbuild_tfree(e, rbias);
    virbuild_tfree(e, rless);
    virbuild_tfree(e, scratch);
    return virbuild_insn_append(e, vir::Op::Xor, vir::Type::I64, 0, x, top, 0);
}

/* an x87 value from the i64 x, signed or unsigned (fild takes the top bit
   as a sign: 2^64 added back when it is set) */
CodegenValue x87_from_integer(CodegenContext *e, uint32_t x, bool sgn)
{
    int rd = x87_object_new(e);

    x87_insn(e, vir::Type::Void, address_of(e, rd), x,
             vir::x87_operand(vir::X87Op::FromInt));
    if (sgn)
        return register_value(rd);
    CodegenValue power = x87_power_of_two(e, 64), zero = quad_constant(e, 0);
    int rpower = virbuild_toreg(e, &power), rzero = virbuild_toreg(e, &zero);
    uint32_t negative = virbuild_insn_append(
        e, vir::Op::Icmp, vir::Type::I32,
        virbuild_integer_condition_code(lex::LexTokenLess, true), x,
        virbuild_constant_integer(e, vir::Type::I64, 0), 0);
    uint32_t addend =
        virbuild_insn_append(e, vir::Op::Select, vir::Type::Ptr, 0, negative,
                             address_of(e, rpower), address_of(e, rzero));
    x87_insn(e, vir::Type::Void, address_of(e, rd), addend,
             vir::x87_operand(vir::X87Op::Add));
    virbuild_tfree(e, rpower);
    virbuild_tfree(e, rzero);
    return register_value(rd);
}

/* a conversion with an x87 side; NULL when it is not one of these */
bool x87_convert(CodegenContext *e, CodegenValue v, cc::AstQualifiedType from,
                 cc::AstQualifiedType to, CodegenValue *out)
{
    cc::Unit *c = e->compile_context;
    SoftKind fs = soft_kind_of(e, from), ts = soft_kind_of(e, to);
    cc::AstTypeKind fk = ast_type_kind(c, from), tk = ast_type_kind(c, to);

    if (fs != SoftX87 && ts != SoftX87)
        return false;
    if (fs == SoftX87 && ts == SoftX87) {
        *out = v;
        return true;
    }
    if (tk == cc::AstTypeKind::Bool) {
        int ra = virbuild_toreg(e, &v);
        uint32_t pa = address_of(e, ra);
        virbuild_tfree(e, ra);
        *out = integer_name(e, x87_insn(e, vir::Type::I32, pa, pa,
                                        vir::x87_operand(vir::X87Op::Test)));
        return true;
    }
    /* binary128, the halves and __int128: the runtime's helpers (an x87
       argument in memory: its object's address; a result in st(0): a v128
       piece) */
    cc::AstQualifiedType x87_type = from;
    if (ts == SoftX87)
        x87_type = to;
    if (fs == SoftQuad || ts == SoftQuad) {
        if (fs == SoftX87) {
            int ra = virbuild_toreg(e, &v);
            uint32_t pa = address_of(e, ra);
            virbuild_tfree(e, ra);
            *out = quad_object(e, quad_call(e, CodegenLibraryExtendxftf2,
                                            quad_type(), x87_type, pa));
        } else {
            *out =
                quad_object(e, quad_call(e, CodegenLibraryTrunctfxf2, x87_type,
                                         quad_type(), quad_get(e, &v)));
        }
        return true;
    }
    if (fs == SoftX87 && (ts == SoftHalf || ts == SoftBfloat)) {
        int helper = CodegenLibraryTruncxfbf2;
        cc::AstQualifiedType rt = primitive(cc::AstTypeKind::Bfloat16);
        if (ts == SoftHalf) {
            helper = CodegenLibraryTruncxfhf2;
            rt = primitive(cc::AstTypeKind::Float16);
        }
        int ra = virbuild_toreg(e, &v);
        uint32_t pa = address_of(e, ra);
        virbuild_tfree(e, ra);
        *out = float_name(
            e, half_from_float_bits(e, quad_call(e, helper, rt, x87_type, pa)));
        return true;
    }
    if (fs == SoftHalf || fs == SoftBfloat) {
        /* (exact through float) */
        uint32_t x = half_extend(e, fs, half_get(e, &v), vir::Type::F32);
        int rd = x87_object_new(e);
        x87_insn(e, vir::Type::Void, address_of(e, rd), x,
                 vir::x87_operand(vir::X87Op::FromFloat));
        *out = register_value(rd);
        return true;
    }
    bool to_wide = fs == SoftX87;
    cc::AstQualifiedType wide = from;
    if (to_wide)
        wide = to;
    if (!codegen_type_is_float(c, wide) &&
        virbuild_walk_type_size(c, wide) > 8) {
        cc::AstTypeKind ik = ast_type_kind(c, wide);
        if (ik != cc::AstTypeKind::Int128 && ik != cc::AstTypeKind::Uint128)
            virbuild_fail(e, virbuild_failure(VirbuildFailureWideInteger));
        if (to_wide) {
            int helper = CodegenLibraryFixunsxfti;
            if (ik == cc::AstTypeKind::Int128)
                helper = CodegenLibraryFixxfti;
            int ra = virbuild_toreg(e, &v);
            uint32_t pa = address_of(e, ra);
            virbuild_tfree(e, ra);
            *out = virbuild_wide_helper_call(e, helper, to, from, 1, &pa);
            return true;
        }
        int helper = CodegenLibraryFloatuntixf;
        if (ik == cc::AstTypeKind::Int128)
            helper = CodegenLibraryFloattixf;
        std::array<uint32_t, 2> words;
        codegen::virbuild_wide_unpack(e, v, words.data());
        CodegenValue r =
            virbuild_wide_helper_call(e, helper, to, from, 1, words.data());
        uint32_t x =
            virbuild_register_read(e, r.register_number, vir::Type::I64x2);
        virbuild_tfree(e, r.register_number);
        *out = quad_object(e, x);
        return true;
    }
    if (fs == SoftX87 &&
        (tk == cc::AstTypeKind::Float || tk == cc::AstTypeKind::Double)) {
        *out =
            float_name(e, x87_result(e, vir::x87_operand(vir::X87Op::ToFloat),
                                     float_type_of(tk), v, nullptr));
        return true;
    }
    if (ts == SoftX87 &&
        (fk == cc::AstTypeKind::Float || fk == cc::AstTypeKind::Double)) {
        uint32_t x = virbuild_walker_value_get(e, &v, float_type_of(fk));
        value_free(e, &v);
        int rd = x87_object_new(e);
        x87_insn(e, vir::Type::Void, address_of(e, rd), x,
                 vir::x87_operand(vir::X87Op::FromFloat));
        *out = register_value(rd);
        return true;
    }
    cc::AstQualifiedType integer = from;
    if (fs == SoftX87)
        integer = to;
    if (!codegen_type_is_integer(c, integer) ||
        codegen_type_is_wide(c, integer) ||
        virbuild_walk_type_size(c, integer) > 8)
        virbuild_fail(e, virbuild_failure(VirbuildFailureWideInteger));
    int size = virbuild_walk_type_size(c, integer);
    bool sgn = virbuild_walk_type_is_signed(c, integer);
    if (fs == SoftX87) {
        /* the width fistp stores, as LLVM's: a signed char or short as
           16 bits, an unsigned one as 32, an unsigned int as 64 (what an
           out-of-range value gives is clang's) */
        uint32_t x = 0, width = 8;
        if (sgn && size <= 2)
            width = 2;
        else if (size <= 2 || (sgn && size == 4))
            width = 4;
        if (size == 8 && !sgn) {
            x = x87_to_unsigned(e, v);
        } else {
            vir::Type ty = vir::Type::I32;
            if (width == 8)
                ty = vir::Type::I64;
            x = x87_result(e, vir::x87_operand(vir::X87Op::ToInt, width), ty, v,
                           nullptr);
        }
        int r = virbuild_treg(e);
        if (size == 8) {
            virbuild_register_write(e, r, x);
        } else {
            virbuild_register_write(
                e, r, virbuild_value_convert(e, x, vir::Type::I32));
            if (size < 4)
                virbuild_ext(e, r, size, sgn);
        }
        *out = register_value(r);
        return true;
    }
    int r = virbuild_toreg(e, &v);
    if (size < 8)
        virbuild_ext(e, r, size, sgn);
    uint32_t x = virbuild_register_read(e, r, vir::Type::I64);
    virbuild_tfree(e, r);
    *out = x87_from_integer(e, x, sgn || size < 8);
    return true;
}

/* an operand of type t as an f32 (a half), f64 or i64x2 (binary128): what the
   arithmetic of kind s computes in */
uint32_t operand_get(CodegenContext *e, SoftKind s, CodegenValue *v)
{
    if (s == SoftQuad)
        return quad_get(e, v);
    return half_extend(e, s, half_get(e, v), vir::Type::F32);
}
} // namespace

namespace gen
{
uint32_t mingw_main_reference()
{
    return fixed_reference(FnMain);
}

uint32_t runtime_reference(Runtime h)
{
    static constexpr std::array helpers = {
        CodegenLibraryUdivti3,
        CodegenLibraryDivti3,
        CodegenLibraryUmodti3,
        CodegenLibraryModti3,
        CodegenLibraryFloattisf,
        CodegenLibraryFloattidf,
        CodegenLibraryFloatuntisf,
        CodegenLibraryFloatuntidf,
        CodegenLibraryFixsfti,
        CodegenLibraryFixdfti,
        CodegenLibraryFixunssfti,
        CodegenLibraryFixunsdfti,
        CodegenLibraryAddtf3,
        CodegenLibrarySubtf3,
        CodegenLibraryMultf3,
        CodegenLibraryDivtf3,
        CodegenLibraryEqtf2,
        CodegenLibraryNetf2,
        CodegenLibraryLttf2,
        CodegenLibraryLetf2,
        CodegenLibraryGttf2,
        CodegenLibraryGetf2,
        CodegenLibraryExtenddftf2,
        CodegenLibraryExtendsftf2,
        CodegenLibraryTrunctfdf2,
        CodegenLibraryTrunctfsf2,
        CodegenLibraryFloatsitf,
        CodegenLibraryFloatditf,
        CodegenLibraryFloatunsitf,
        CodegenLibraryFloatunditf,
        CodegenLibraryFloattitf,
        CodegenLibraryFloatuntitf,
        CodegenLibraryFixtfsi,
        CodegenLibraryFixtfdi,
        CodegenLibraryFixunstfsi,
        CodegenLibraryFixunstfdi,
        CodegenLibraryFixtfti,
        CodegenLibraryFixunstfti,
        CodegenLibraryExtendxftf2,
        CodegenLibraryTrunctfxf2,
        CodegenLibraryTruncsfbf2,
        CodegenLibraryTruncdfbf2,
        CodegenLibraryTruncxfbf2,
        CodegenLibraryTrunctfbf2,
        CodegenLibraryExtendhfsf2,
        CodegenLibraryTruncsfhf2,
        CodegenLibraryTruncdfhf2,
        CodegenLibraryTruncxfhf2,
        CodegenLibraryTrunctfhf2,
        CodegenLibraryFloattixf,
        CodegenLibraryFloatuntixf,
        CodegenLibraryFixxfti,
        CodegenLibraryFixunsxfti,
        CodegenLibraryMulsc3,
        CodegenLibraryMuldc3,
        CodegenLibraryDivsc3,
        CodegenLibraryDivdc3,
        CodegenLibraryMulxc3,
        CodegenLibraryDivxc3,
        CodegenLibraryMultc3,
        CodegenLibraryDivtc3,
        CodegenLibraryAtomicLoad,
        CodegenLibraryAtomicStore,
        CodegenLibraryAtomicExchange,
        CodegenLibraryAtomicCompareExchange,
        CodegenLibraryAtomicLoad16,
        CodegenLibraryAtomicStore16,
        CodegenLibraryAtomicExchange16,
        CodegenLibraryAtomicCompareExchange16,
        CodegenLibraryAtomicFetchAdd16,
        CodegenLibraryAtomicFetchSub16,
        CodegenLibraryAtomicFetchAnd16,
        CodegenLibraryAtomicFetchOr16,
        CodegenLibraryAtomicFetchXor16,
        CodegenLibraryAtomicFetchNand16,
        CodegenLibraryClearCache,
    };
    return fixed_reference(helpers[static_cast<size_t>(h)]);
}
} // namespace gen

/* binary128 <-> __int128: __fixtfti, __fixunstfti, __floattitf,
   __floatuntitf, the integer as its two words */
CodegenValue virbuild_quad_wide_convert(CodegenContext *e, CodegenValue v,
                                        cc::AstQualifiedType from,
                                        cc::AstQualifiedType to)
{
    cc::Unit *c = e->compile_context;
    cc::AstTypeKind fk = ast_type_kind(c, from), tk = ast_type_kind(c, to);
    bool to_wide =
        tk == cc::AstTypeKind::Int128 || tk == cc::AstTypeKind::Uint128;
    if (!to_wide && fk != cc::AstTypeKind::Int128 &&
        fk != cc::AstTypeKind::Uint128)
        virbuild_fail(e, virbuild_failure(VirbuildFailureWideInteger));
    if (to_wide) {
        int helper = CodegenLibraryFixunstfti;
        if (tk == cc::AstTypeKind::Int128)
            helper = CodegenLibraryFixtfti;
        uint32_t x = quad_get(e, &v);
        return virbuild_wide_helper_call(e, helper, to, from, 1, &x);
    }
    int helper = CodegenLibraryFloatuntitf;
    if (fk == cc::AstTypeKind::Int128)
        helper = CodegenLibraryFloattitf;
    std::array<uint32_t, 2> words;
    virbuild_wide_unpack(e, v, words.data());
    CodegenValue r =
        virbuild_wide_helper_call(e, helper, to, from, 1, words.data());
    uint32_t x = virbuild_register_read(e, r.register_number, vir::Type::I64x2);
    virbuild_tfree(e, r.register_number);
    return quad_object(e, x);
}

bool virbuild_type_is_soft_float(CodegenContext *e, cc::AstQualifiedType t)
{
    return soft_kind_of(e, t) != SoftNone;
}

CodegenValue virbuild_soft_fconst(CodegenContext *e, uint64_t bits)
{
    return float_name(
        e, virbuild_constant_integer(e, vir::Type::I32,
                                     static_cast<int64_t>(bits & 0xffff)));
}

CodegenValue virbuild_soft_fbin(CodegenContext *e, int op,
                                cc::AstQualifiedType t, CodegenValue a,
                                CodegenValue b)
{
    SoftKind s = soft_kind_of(e, t);
    int k = 0;
    if (op == lex::LexTokenPlus) {
        k = 0;
    } else if (op == lex::LexTokenMinus) {
        k = 1;
    } else if (op == lex::LexTokenStar) {
        k = 2;
    } else {
        k = 3;
    }
    if (s == SoftX87)
        return x87_binary(e, static_cast<uint32_t>(k), a, b);
    uint32_t x = operand_get(e, s, &a), y = operand_get(e, s, &b);
    if (s == SoftQuad) {
        static std::array<const int, 4> helpers = {
            CodegenLibraryAddtf3, CodegenLibrarySubtf3, CodegenLibraryMultf3,
            CodegenLibraryDivtf3};
        std::array<cc::AstQualifiedType, 2> types = {quad_type(), quad_type()};
        std::array<uint32_t, 2> values = {x, y};
        return quad_object(e, virbuild_helper_call(
                                  e, helpers[static_cast<size_t>(k)],
                                  quad_type(), types.data(), values.data(), 2));
    }
    uint32_t v = virbuild_insn_append(
        e, static_cast<vir::Op>(std::to_underlying(vir::Op::Fadd) + k),
        vir::Type::F32, 0, x, y, 0);
    return float_name(e, half_round(e, s, v, vir::Type::F32));
}

CodegenValue virbuild_soft_fneg(CodegenContext *e, cc::AstQualifiedType t,
                                CodegenValue a, bool absolute)
{
    SoftKind s = soft_kind_of(e, t);

    if (s == SoftQuad)
        return quad_sign(e, a, absolute);
    if (s == SoftX87)
        return quad_sign(e, a, absolute, 0x8000);
    uint32_t x = half_get(e, &a);
    if (absolute) {
        x = virbuild_insn_append(
            e, vir::Op::And, vir::Type::I32, 0, x,
            virbuild_constant_integer(e, vir::Type::I32, 0x7fff), 0);
    } else {
        x = virbuild_insn_append(
            e, vir::Op::Xor, vir::Type::I32, 0, x,
            virbuild_constant_integer(e, vir::Type::I32, 0x8000), 0);
    }
    return float_name(e, x);
}

CodegenValue virbuild_soft_fsqrt(CodegenContext *e, cc::AstQualifiedType t,
                                 CodegenValue a)
{
    SoftKind s = soft_kind_of(e, t);

    if (s == SoftQuad)
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureUnsupportedFloatingType));
    if (s == SoftX87)
        return x87_unary(e, vir::x87_operand(vir::X87Op::SquareRoot), a);
    /* (a float's square root rounded again is the half's: 24 >= 2 * 11 + 2) */
    uint32_t x = operand_get(e, s, &a);
    x = virbuild_insn_append(e, vir::Op::Fsqrt, vir::Type::F32, 0, x, 0, 0);
    return float_name(e, half_round(e, s, x, vir::Type::F32));
}

CodegenValue virbuild_soft_fcmp(CodegenContext *e, int op,
                                cc::AstQualifiedType t, CodegenValue a,
                                CodegenValue b)
{
    SoftKind s = soft_kind_of(e, t);
    if (s == SoftX87)
        return integer_name(e,
                            x87_result(e,
                                       vir::x87_operand(vir::X87Op::Compare,
                                                        float_condition(e, op)),
                                       vir::Type::I32, a, &b));
    uint32_t x = operand_get(e, s, &a), y = operand_get(e, s, &b);

    if (s == SoftQuad)
        return integer_name(e, quad_compare(e, op, x, y));
    CodegenValue fa = float_name(e, x), fb = float_name(e, y);
    return virbuild_fcmp(e, op, primitive(cc::AstTypeKind::Float), fa, fb);
}

/* a conversion with a binary128 or half side (to may be _Bool) */
CodegenValue virbuild_soft_cvt(CodegenContext *e, CodegenValue v,
                               cc::AstQualifiedType from,
                               cc::AstQualifiedType to)
{
    cc::Unit *c = e->compile_context;
    SoftKind fs = soft_kind_of(e, from), ts = soft_kind_of(e, to);
    cc::AstTypeKind fk = ast_type_kind(c, from), tk = ast_type_kind(c, to);

    /* (Windows x64's long double, x87's by reference: not yet) */
    if (target_is_windows(c) && (fk == cc::AstTypeKind::LongDouble ||
                                 tk == cc::AstTypeKind::LongDouble))
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureUnsupportedFloatingType));
    if (fs == ts && fs != SoftNone && fs != SoftQuad)
        return v;
    CodegenValue converted{};
    if (x87_convert(e, v, from, to, &converted))
        return converted;
    if (fs == SoftX87 || ts == SoftX87)
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureUnsupportedFloatingType));
    if (fs == SoftQuad && ts == SoftQuad)
        return v;
    if (tk == cc::AstTypeKind::Bool) {
        if (fs == SoftQuad) { /* (its bits but the sign: a NaN is true) */
            int q = virbuild_toreg(e, &v), w = virbuild_treg(e);
            CodegenLvalue at = {.kind = CodegenLvalueRegister,
                                .register_number = static_cast<uint8_t>(q),
                                .align = 8};
            virbuild_load(e, w, &at, 8, false);
            uint32_t lo = virbuild_register_read(e, w, vir::Type::I64);
            at.offset = 8;
            virbuild_load(e, w, &at, 8, false);
            uint32_t hi = virbuild_insn_append(
                e, vir::Op::Shl, vir::Type::I64, 0,
                virbuild_register_read(e, w, vir::Type::I64),
                virbuild_constant_integer(e, vir::Type::I64, 1), 0);
            virbuild_tfree(e, w);
            virbuild_tfree(e, q);
            uint32_t bits = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64,
                                                 0, lo, hi, 0);
            return integer_name(
                e,
                virbuild_insn_append(
                    e, vir::Op::Icmp, vir::Type::I32,
                    virbuild_integer_condition_code(
                        lex::LexTokenExclamationEqual, false),
                    bits, virbuild_constant_integer(e, vir::Type::I64, 0), 0));
        }
        /* (a NaN is true, as either zero is false) */
        uint32_t x = virbuild_insn_append(
            e, vir::Op::And, vir::Type::I32, 0, half_get(e, &v),
            virbuild_constant_integer(e, vir::Type::I32, 0x7fff), 0);
        return integer_name(
            e, virbuild_insn_append(
                   e, vir::Op::Icmp, vir::Type::I32,
                   virbuild_integer_condition_code(
                       lex::LexTokenExclamationEqual, false),
                   x, virbuild_constant_integer(e, vir::Type::I32, 0), 0));
    }
    /* binary128 to and from float and double */
    if (fs == SoftQuad &&
        (tk == cc::AstTypeKind::Float || tk == cc::AstTypeKind::Double ||
         (tk == cc::AstTypeKind::LongDouble && ts == SoftNone))) {
        int helper = CodegenLibraryTrunctfdf2;
        if (tk == cc::AstTypeKind::Float)
            helper = CodegenLibraryTrunctfsf2;
        return float_name(
            e, quad_call(e, helper, to, quad_type(), quad_get(e, &v)));
    }
    if (ts == SoftQuad &&
        (fk == cc::AstTypeKind::Float || fk == cc::AstTypeKind::Double ||
         (fk == cc::AstTypeKind::LongDouble && fs == SoftNone))) {
        int helper = CodegenLibraryExtenddftf2;
        vir::Type ty = vir::Type::F64;
        if (fk == cc::AstTypeKind::Float)
            helper = CodegenLibraryExtendsftf2, ty = vir::Type::F32;
        uint32_t x = virbuild_walker_value_get(e, &v, ty);
        value_free(e, &v);
        bool negated = false;
        uint32_t known = x;
        /* (-1.0: the negation of a constant) */
        if (e->vir_builder->f.insns[x].op == vir::Op::Fneg &&
            e->vir_builder->f.insns[x].type == ty)
            known = e->vir_builder->f.insns[x].a, negated = true;
        const vir::Insn &k = e->vir_builder->f.insns[known];
        if (k.op == vir::Op::Fconst && k.type == ty) {
            double d = 0.0;
            if (ty == vir::Type::F32) {
                float f = 0.0;
                uint32_t fb = k.b;
                memcpy(&f, &fb, 4);
                d = f;
            } else {
                uint64_t bits = k.b | static_cast<uint64_t>(k.c) << 32;
                memcpy(&d, &bits, 8);
            }
            /* (a NaN keeps its conversion: its payload) */
            if (negated)
                d = -d;
            if (!isnan(d))
                return quad_constant(e, common::softfloat_of_double(d));
        }
        return quad_object(e, quad_call(e, helper, quad_type(), from, x));
    }
    /* binary128 and halves */
    if (fs == SoftQuad && ts != SoftNone)
        return float_name(e, half_from_quad(e, ts, quad_get(e, &v)));
    if (ts == SoftQuad && fs != SoftNone) {
        uint32_t x = half_extend(e, fs, half_get(e, &v), vir::Type::F32);
        return quad_object(e,
                           quad_call(e, CodegenLibraryExtendsftf2, quad_type(),
                                     primitive(cc::AstTypeKind::Float), x));
    }
    /* halves and float, double, the other half */
    if (fs != SoftNone && codegen_type_is_float(c, to) && ts == SoftNone) {
        vir::Type ty = float_type_of(tk);
        if (tk == cc::AstTypeKind::LongDouble)
            ty = vir::Type::F64;
        return float_name(e, half_extend(e, fs, half_get(e, &v), ty));
    }
    if (ts != SoftNone && codegen_type_is_float(c, from)) {
        uint32_t x = 0;
        vir::Type ty = vir::Type::F32;
        if (fs != SoftNone) {
            x = half_extend(e, fs, half_get(e, &v), ty);
        } else {
            ty = float_type_of(fk);
            if (fk == cc::AstTypeKind::LongDouble)
                ty = vir::Type::F64;
            x = virbuild_walker_value_get(e, &v, ty);
            value_free(e, &v);
        }
        return float_name(e, half_round(e, ts, x, ty));
    }
    /* integers: a half through float (exact one way; rounded twice the
       other, as clang's promotion), binary128 by the runtime */
    if (fs == SoftHalf || fs == SoftBfloat) {
        CodegenValue f =
            float_name(e, half_extend(e, fs, half_get(e, &v), vir::Type::F32));
        return virbuild_cvt(e, f, primitive(cc::AstTypeKind::Float), to);
    }
    if (ts == SoftHalf || ts == SoftBfloat) {
        CodegenValue f =
            virbuild_cvt(e, v, from, primitive(cc::AstTypeKind::Float));
        uint32_t x = virbuild_walker_value_get(e, &f, vir::Type::F32);
        value_free(e, &f);
        return float_name(e, half_round(e, ts, x, vir::Type::F32));
    }
    cc::AstQualifiedType integer = from;
    if (fs == SoftQuad)
        integer = to;
    if (codegen_type_is_wide(c, integer) ||
        virbuild_walk_type_size(c, integer) > 8)
        return virbuild_quad_wide_convert(e, v, from, to);
    if (fs == SoftQuad) {
        int size = virbuild_walk_type_size(c, to);
        bool sgn = virbuild_walk_type_is_signed(c, to);
        int helper = 0;
        cc::AstQualifiedType rt = primitive(cc::AstTypeKind::LongLong);
        if (size == 8) {
            if (sgn) {
                helper = CodegenLibraryFixtfdi;
            } else {
                helper = CodegenLibraryFixunstfdi;
            }
        } else if (size == 4 && !sgn) {
            helper = CodegenLibraryFixunstfsi;
            rt = primitive(cc::AstTypeKind::UnsignedInt);
        } else {
            helper = CodegenLibraryFixtfsi;
            rt = primitive(cc::AstTypeKind::Int);
        }
        uint32_t x = quad_call(e, helper, rt, quad_type(), quad_get(e, &v));
        int r = virbuild_treg(e);
        if (size == 8) {
            virbuild_register_write(e, r, x);
        } else {
            virbuild_register_write(
                e, r, virbuild_value_convert(e, x, vir::Type::I32));
            if (size < 4)
                virbuild_ext(e, r, size, sgn);
        }
        return register_value(r);
    }
    { /* an integer to binary128 */
        int size = virbuild_walk_type_size(c, from);
        bool sgn = virbuild_walk_type_is_signed(c, from);
        if (v.kind == CodegenValueConstant && size <= 8) {
            I128 k = v.integer;
            if (size < 8) {
                int shift = 128 - 8 * size;
                if (sgn)
                    k = static_cast<I128>(static_cast<U128>(k) << shift) >>
                        shift;
                else
                    k = static_cast<I128>((static_cast<U128>(k) << shift) >>
                                          shift);
            } else if (sgn) {
                k = static_cast<int64_t>(k);
            } else {
                k = static_cast<I128>(static_cast<uint64_t>(k));
            }
            return quad_constant(e, common::softfloat_of_integer(k, sgn));
        }
        int r = virbuild_toreg(e, &v);
        int helper = 0;
        cc::AstQualifiedType at = 0;
        uint32_t x = 0;

        if (size < 8)
            virbuild_ext(e, r, size, sgn);
        if (size == 8) {
            if (sgn) {
                helper = CodegenLibraryFloatditf;
                at = primitive(cc::AstTypeKind::LongLong);
            } else {
                helper = CodegenLibraryFloatunditf;
                at = primitive(cc::AstTypeKind::UnsignedLongLong);
            }
            x = virbuild_register_read(e, r, vir::Type::I64);
        } else if (size == 4 && !sgn) {
            helper = CodegenLibraryFloatunsitf;
            at = primitive(cc::AstTypeKind::UnsignedInt);
            x = virbuild_register_read(e, r, vir::Type::I64);
        } else {
            helper = CodegenLibraryFloatsitf;
            at = primitive(cc::AstTypeKind::Int);
            x = virbuild_register_read(e, r, vir::Type::I64);
        }
        virbuild_tfree(e, r);
        return quad_object(e, quad_call(e, helper, quad_type(), at, x));
    }
}
} // namespace codegen

} // extern "C++"
