/* The floating types VIR has no type of (SPEC-vir.md 7.6): IEEE binary128
 * (long double on arm64 Linux, __float128), whose value is the walker's
 * 16-byte object and whose arithmetic is the runtime's (__addtf3, ...),
 * x86-64's x87 long double, a 16-byte object too, whose arithmetic is VIR's
 * x87 instruction on the objects' addresses, and
 * the halves (_Float16, __bf16), an i32 with the bits in its low 16 (the rest
 * zero), whose arithmetic is float's: converted, computed, rounded back, as
 * clang does without FEAT_FP16. */
#include <array>
#include "common/literal.h"
#include "common/softfloat.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include <math.h>

namespace codegen
{
} // namespace codegen

namespace
{
enum SoftKind {
    SOFT_NONE,   /* float or double: VIR's own */
    SOFT_QUAD,   /* IEEE binary128 */
    SOFT_HALF,   /* _Float16 */
    SOFT_BFLOAT, /* __bf16 */
    SOFT_X87,    /* x86-64's long double: 80 bits in a 16-byte object */
};

SoftKind soft_kind_of(codegen_context *e, cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    int k = KIND(c, t);

    if (k == cc::AST_TYPE_FLOAT16)
        return SOFT_HALF;
    if (k == cc::AST_TYPE_BFLOAT16)
        return SOFT_BFLOAT;
    if (k == cc::AST_TYPE_LONG_DOUBLE && CODEGEN_IS_X64(c) &&
        codegen_type_size(c, t) == 16)
        return SOFT_X87;
    if (k == cc::AST_TYPE_FLOAT128 ||
        (k == cc::AST_TYPE_LONG_DOUBLE && !CODEGEN_IS_X64(c) &&
         codegen_type_size(c, t) == 16))
        return SOFT_QUAD;
    return SOFT_NONE;
}

cc::ast_qualified_type primitive(int k)
{
    return codegen_type_primitive(k);
}

codegen_value register_value(int r)
{
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = static_cast<uint8_t>(r));
}

void value_free(codegen_context *e, const codegen_value *v)
{
    if (v->kind == CODEGEN_VALUE_REGISTER)
        virbuild_tfree(e, v->register_number);
}

/* x in a new float name (the walker's names of float values hold halves too) */
codegen_value float_name(codegen_context *e, uint32_t x)
{
    int r = virbuild_ftreg(e);

    virbuild_register_write(e, r, x);
    return register_value(r);
}

codegen_value integer_name(codegen_context *e, uint32_t x)
{
    int r = virbuild_treg(e);

    virbuild_register_write(e, r, x);
    return register_value(r);
}

/* ---- binary128 ---- */

/* the binary128 object at v's address, as an i64x2 */
uint32_t quad_get(codegen_context *e, codegen_value *v)
{
    int q = virbuild_toreg(e, v);
    uint32_t x = virbuild_vector_load(e, vir::Type::I64x2, 8, q, 0);

    virbuild_tfree(e, q);
    return x;
}

/* x, an i64x2, in a new 16-byte object: its address */
codegen_value quad_object(codegen_context *e, uint32_t x)
{
    codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                         .align = 16,
                         .offset = virbuild_walk_slot_temporary(e, 16, 16)};

    virbuild_vector_store(e, x, vir::Type::I64x2, &at);
    return register_value(virbuild_laddr(e, &at));
}

/* the binary128 constant q in a new 16-byte object: its address (a constant
   conversion folded, as the direct emitter and clang) */
codegen_value quad_constant(codegen_context *e, u128 q)
{
    codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                         .align = 16,
                         .offset = virbuild_walk_slot_temporary(e, 16, 16)};

    for (int half = 0; half < 2; half++) {
        codegen_value w = codegen_value_constant(static_cast<i128>(
            static_cast<int64_t>(static_cast<uint64_t>(q >> (64 * half)))));
        int r = virbuild_toreg(e, &w);
        codegen_lvalue part = at;

        part.offset += 8 * half;
        virbuild_store(e, r, &part, 8);
        virbuild_tfree(e, r);
    }
    return register_value(virbuild_laddr(e, &at));
}

uint32_t quad_call(codegen_context *e, int helper, cc::ast_qualified_type rt,
                   cc::ast_qualified_type t0, uint32_t x0)
{
    return codegen::virbuild_helper_call(e, helper, rt, &t0, &x0, 1);
}

cc::ast_qualified_type quad_type()
{
    return primitive(cc::AST_TYPE_FLOAT128);
}

/* the high word of a binary128 object with its sign bit changed (and: clear,
   else flip), in a new object (x87: the sign is bit 15 of that word) */
codegen_value quad_sign(codegen_context *e, codegen_value a, bool clear,
                        uint64_t sign = UINT64_C(1) << 63)
{
    int q = virbuild_toreg(e, &a);
    codegen_lvalue lo = {.kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = static_cast<uint8_t>(q),
                         .align = 8},
                   hi = lo;
    codegen_lvalue to = {.kind = CODEGEN_LVALUE_FRAME,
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
    to.offset += 8;
    virbuild_store(e, w, &to, 8);
    to.offset -= 8;
    virbuild_tfree(e, w);
    virbuild_tfree(e, q);
    return register_value(virbuild_laddr(e, &to));
}

/* a helper's int result r compared with 0 as cc (an icmp condition) */
uint32_t helper_result_test(codegen_context *e, uint32_t r, int op)
{
    r = virbuild_value_convert(e, r, vir::Type::I32);
    return virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                virbuild_integer_condition_code(op, true), r,
                                virbuild_constant_integer(e, vir::Type::I32, 0),
                                0);
}

/* x op y on binary128 values as 0 or 1 (false when unordered, but for !=) */
uint32_t quad_compare(codegen_context *e, int op, uint32_t x, uint32_t y)
{
    std::array<cc::ast_qualified_type, 2> types = {quad_type(), quad_type()};
    std::array<uint32_t, 2> values = {x, y};
    cc::ast_qualified_type it = primitive(cc::AST_TYPE_INT);
    int helper, test;

    switch (op) {
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        helper = CODEGEN_LIBRARY_EQTF2, test = lex::LEX_TOKEN_EQUAL_EQUAL;
        break;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        helper = CODEGEN_LIBRARY_NETF2, test = lex::LEX_TOKEN_EXCLAMATION_EQUAL;
        break;
    case lex::LEX_TOKEN_LESS:
        helper = CODEGEN_LIBRARY_LTTF2, test = lex::LEX_TOKEN_LESS;
        break;
    case lex::LEX_TOKEN_LESS_EQUAL:
        helper = CODEGEN_LIBRARY_LETF2, test = lex::LEX_TOKEN_LESS_EQUAL;
        break;
    case lex::LEX_TOKEN_GREATER:
        helper = CODEGEN_LIBRARY_GTTF2, test = lex::LEX_TOKEN_GREATER;
        break;
    case lex::LEX_TOKEN_GREATER_EQUAL:
        helper = CODEGEN_LIBRARY_GETF2, test = lex::LEX_TOKEN_GREATER_EQUAL;
        break;
    case WALK_FLOAT_COMPARE_UNORDERED:
        helper = CODEGEN_LIBRARY_UNORDTF2,
        test = lex::LEX_TOKEN_EXCLAMATION_EQUAL;
        break;
    case WALK_FLOAT_COMPARE_ORDERED_NOT_EQUAL: {
        /* both ordered inequalities are false for NaN */
        uint32_t lt = quad_compare(e, lex::LEX_TOKEN_LESS, x, y);
        uint32_t gt = quad_compare(e, lex::LEX_TOKEN_GREATER, x, y);
        return virbuild_insn_append(e, vir::Op::Or, vir::Type::I32, 0, lt, gt,
                                    0);
    }
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_float_comparison));
    }
    return helper_result_test(e,
                              codegen::virbuild_helper_call(e, helper, it,
                                                            types.data(),
                                                            values.data(), 2),
                              test);
}

/* ---- halves ---- */

uint32_t half_get(codegen_context *e, codegen_value *v)
{
    uint32_t x = virbuild_walker_value_get(e, v, vir::Type::I32);

    value_free(e, v);
    return x;
}

/* the low 16 bits of x (an i32) */
uint32_t half_bits(codegen_context *e, uint32_t x)
{
    return virbuild_insn_append(
        e, vir::Op::And, vir::Type::I32, 0, x,
        virbuild_constant_integer(e, vir::Type::I32, 0xffff), 0);
}

/* a half helper's argument or result: its bits in an f32's */
uint32_t half_as_float_bits(codegen_context *e, uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F32, 0, x, 0,
                                0);
}
uint32_t half_from_float_bits(codegen_context *e, uint32_t x)
{
    return half_bits(e, virbuild_insn_append(e, vir::Op::Bitcast,
                                             vir::Type::I32, 0, x, 0, 0));
}

vir::Type float_type_of(int k)
{
    if (k == cc::AST_TYPE_FLOAT)
        return vir::Type::F32;
    return vir::Type::F64;
}

/* the half x (kind s) exactly as a float of VIR type ty */
uint32_t half_extend(codegen_context *e, SoftKind s, uint32_t x, vir::Type ty)
{
    if (s == SOFT_BFLOAT) { /* its bits are a float's high half */
        x = virbuild_insn_append(
            e, vir::Op::Shl, vir::Type::I32, 0, x,
            virbuild_constant_integer(e, vir::Type::I32, 16), 0);
        x = virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F32, 0, x, 0,
                                 0);
    } else if (CODEGEN_IS_X64(e->compile_context)) {
        cc::ast_qualified_type t = primitive(cc::AST_TYPE_FLOAT16);
        uint32_t b = half_as_float_bits(e, x);
        x = codegen::virbuild_helper_call(e, CODEGEN_LIBRARY_EXTENDHFSF2,
                                          primitive(cc::AST_TYPE_FLOAT), &t, &b,
                                          1);
    } else {
        return virbuild_insn_append(e, vir::Op::Hext, ty, 0, x, 0, 0);
    }
    if (ty == vir::Type::F64)
        x = virbuild_insn_append(e, vir::Op::Fext, vir::Type::F64, 0, x, 0, 0);
    return x;
}

/* the float x (VIR type ty) rounded to a half of kind s */
uint32_t half_round(codegen_context *e, SoftKind s, uint32_t x, vir::Type ty)
{
    cc::ast_qualified_type t = primitive(cc::AST_TYPE_FLOAT);
    if (ty == vir::Type::F64)
        t = primitive(cc::AST_TYPE_DOUBLE);
    if (s == SOFT_HALF && !CODEGEN_IS_X64(e->compile_context))
        return virbuild_insn_append(e, vir::Op::Htrunc, vir::Type::I32, 0, x, 0,
                                    0);
    int helper;
    cc::ast_qualified_type rt;
    if (s == SOFT_HALF) {
        rt = primitive(cc::AST_TYPE_FLOAT16);
        if (ty == vir::Type::F64) {
            helper = CODEGEN_LIBRARY_TRUNCDFHF2;
        } else {
            helper = CODEGEN_LIBRARY_TRUNCSFHF2;
        }
    } else {
        rt = primitive(cc::AST_TYPE_BFLOAT16);
        if (ty == vir::Type::F64) {
            helper = CODEGEN_LIBRARY_TRUNCDFBF2;
        } else {
            helper = CODEGEN_LIBRARY_TRUNCSFBF2;
        }
    }
    return half_from_float_bits(
        e, codegen::virbuild_helper_call(e, helper, rt, &t, &x, 1));
}

/* a binary128 value rounded to a half of kind s */
uint32_t half_from_quad(codegen_context *e, SoftKind s, uint32_t x)
{
    int helper = CODEGEN_LIBRARY_TRUNCTFBF2;
    cc::ast_qualified_type rt = primitive(cc::AST_TYPE_BFLOAT16);
    if (s == SOFT_HALF) {
        helper = CODEGEN_LIBRARY_TRUNCTFHF2;
        rt = primitive(cc::AST_TYPE_FLOAT16);
    }
    return half_from_float_bits(e, quad_call(e, helper, rt, quad_type(), x));
}

/* ---- x87 long double (x86-64) ---- */

/* fcmp's condition of a comparison (SPEC-vir.md 7.3) */
uint32_t float_condition(codegen_context *e, int op)
{
    switch (op) {
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        return 0;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        return 1;
    case lex::LEX_TOKEN_LESS:
        return 2;
    case lex::LEX_TOKEN_LESS_EQUAL:
        return 3;
    case lex::LEX_TOKEN_GREATER:
        return 4;
    case lex::LEX_TOKEN_GREATER_EQUAL:
        return 5;
    case WALK_FLOAT_COMPARE_UNORDERED:
        return 6;
    case WALK_FLOAT_COMPARE_ORDERED_NOT_EQUAL:
        return 7;
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_float_comparison));
    }
}

/* a new 16-byte object: its address in a new name */
int x87_object_new(codegen_context *e)
{
    codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                         .align = 16,
                         .offset = virbuild_walk_slot_temporary(e, 16, 16)};
    return virbuild_laddr(e, &at);
}

uint32_t address_of(codegen_context *e, int r)
{
    return virbuild_register_read(e, r, vir::Type::Ptr);
}

uint32_t x87_insn(codegen_context *e, vir::Type type, uint32_t a, uint32_t b,
                  uint32_t code)
{
    return virbuild_insn_append(e, vir::Op::X87, type, 0, a, b, code);
}

/* the x87 value 2^n (n 63 or 64) in a new object: its address */
codegen_value x87_power_of_two(codegen_context *e, int n)
{
    return quad_constant(e, static_cast<u128>(0x3fff + n) << 64 |
                                (UINT64_C(1) << 63));
}

/* a op b, in a new object */
codegen_value x87_binary(codegen_context *e, uint32_t code, codegen_value a,
                         codegen_value b)
{
    int ra = virbuild_toreg(e, &a), rb = virbuild_toreg(e, &b),
        rd = x87_object_new(e);

    virbuild_copy(e, rd, ra, 16);
    x87_insn(e, vir::Type::Void, address_of(e, rd), address_of(e, rb), code);
    virbuild_tfree(e, ra);
    virbuild_tfree(e, rb);
    return register_value(rd);
}

codegen_value x87_unary(codegen_context *e, uint32_t code, codegen_value a)
{
    int ra = virbuild_toreg(e, &a), rd = x87_object_new(e);

    x87_insn(e, vir::Type::Void, address_of(e, rd), address_of(e, ra), code);
    virbuild_tfree(e, ra);
    return register_value(rd);
}

/* an x87 value to float or double (ty), an integer (an i64, truncated
   toward zero, signed) or a comparison: the instruction's result */
uint32_t x87_result(codegen_context *e, uint32_t code, vir::Type ty,
                    codegen_value a, codegen_value *b)
{
    int ra = virbuild_toreg(e, &a), rb;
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
uint32_t x87_to_unsigned(codegen_context *e, codegen_value a)
{
    int ra = virbuild_toreg(e, &a);
    codegen_value bias = x87_power_of_two(e, 63);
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
codegen_value x87_from_integer(codegen_context *e, uint32_t x, bool sgn)
{
    int rd = x87_object_new(e);

    x87_insn(e, vir::Type::Void, address_of(e, rd), x,
             vir::x87_operand(vir::X87Op::FromInt));
    if (sgn)
        return register_value(rd);
    codegen_value power = x87_power_of_two(e, 64), zero = quad_constant(e, 0);
    int rpower = virbuild_toreg(e, &power), rzero = virbuild_toreg(e, &zero);
    uint32_t negative = virbuild_insn_append(
        e, vir::Op::Icmp, vir::Type::I32,
        virbuild_integer_condition_code(lex::LEX_TOKEN_LESS, true), x,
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
bool x87_convert(codegen_context *e, codegen_value v,
                 cc::ast_qualified_type from, cc::ast_qualified_type to,
                 codegen_value *out)
{
    cc::Context *c = e->compile_context;
    SoftKind fs = soft_kind_of(e, from), ts = soft_kind_of(e, to);
    int fk = KIND(c, from), tk = KIND(c, to);

    if (fs != SOFT_X87 && ts != SOFT_X87)
        return false;
    if (fs == SOFT_X87 && ts == SOFT_X87) {
        *out = v;
        return true;
    }
    if (tk == cc::AST_TYPE_BOOL) {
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
    cc::ast_qualified_type x87_type = from;
    if (ts == SOFT_X87)
        x87_type = to;
    if (fs == SOFT_QUAD || ts == SOFT_QUAD) {
        if (fs == SOFT_X87) {
            int ra = virbuild_toreg(e, &v);
            uint32_t pa = address_of(e, ra);
            virbuild_tfree(e, ra);
            *out = quad_object(e, quad_call(e, CODEGEN_LIBRARY_EXTENDXFTF2,
                                            quad_type(), x87_type, pa));
        } else {
            *out = quad_object(e, quad_call(e, CODEGEN_LIBRARY_TRUNCTFXF2,
                                            x87_type, quad_type(),
                                            quad_get(e, &v)));
        }
        return true;
    }
    if (fs == SOFT_X87 && (ts == SOFT_HALF || ts == SOFT_BFLOAT)) {
        int helper = CODEGEN_LIBRARY_TRUNCXFBF2;
        cc::ast_qualified_type rt = primitive(cc::AST_TYPE_BFLOAT16);
        if (ts == SOFT_HALF) {
            helper = CODEGEN_LIBRARY_TRUNCXFHF2;
            rt = primitive(cc::AST_TYPE_FLOAT16);
        }
        int ra = virbuild_toreg(e, &v);
        uint32_t pa = address_of(e, ra);
        virbuild_tfree(e, ra);
        *out = float_name(
            e, half_from_float_bits(e, quad_call(e, helper, rt, x87_type, pa)));
        return true;
    }
    if (fs == SOFT_HALF || fs == SOFT_BFLOAT) {
        /* (exact through float) */
        uint32_t x = half_extend(e, fs, half_get(e, &v), vir::Type::F32);
        int rd = x87_object_new(e);
        x87_insn(e, vir::Type::Void, address_of(e, rd), x,
                 vir::x87_operand(vir::X87Op::FromFloat));
        *out = register_value(rd);
        return true;
    }
    bool to_wide = fs == SOFT_X87;
    cc::ast_qualified_type wide = from;
    if (to_wide)
        wide = to;
    if (!codegen_type_is_float(c, wide) &&
        virbuild_walk_type_size(c, wide) > 8) {
        int ik = KIND(c, wide);
        if (ik != cc::AST_TYPE_INT128 && ik != cc::AST_TYPE_UINT128)
            virbuild_fail(e, VIRBUILD_FAILURE(wide_integer));
        if (to_wide) {
            int helper = CODEGEN_LIBRARY_FIXUNSXFTI;
            if (ik == cc::AST_TYPE_INT128)
                helper = CODEGEN_LIBRARY_FIXXFTI;
            int ra = virbuild_toreg(e, &v);
            uint32_t pa = address_of(e, ra);
            virbuild_tfree(e, ra);
            *out = virbuild_wide_helper_call(e, helper, to, from, 1, &pa);
            return true;
        }
        int helper = CODEGEN_LIBRARY_FLOATUNTIXF;
        if (ik == cc::AST_TYPE_INT128)
            helper = CODEGEN_LIBRARY_FLOATTIXF;
        std::array<uint32_t, 2> words;
        codegen::virbuild_wide_unpack(e, v, words.data());
        codegen_value r =
            virbuild_wide_helper_call(e, helper, to, from, 1, words.data());
        uint32_t x =
            virbuild_register_read(e, r.register_number, vir::Type::I64x2);
        virbuild_tfree(e, r.register_number);
        *out = quad_object(e, x);
        return true;
    }
    if (fs == SOFT_X87 &&
        (tk == cc::AST_TYPE_FLOAT || tk == cc::AST_TYPE_DOUBLE)) {
        *out =
            float_name(e, x87_result(e, vir::x87_operand(vir::X87Op::ToFloat),
                                     float_type_of(tk), v, nullptr));
        return true;
    }
    if (ts == SOFT_X87 &&
        (fk == cc::AST_TYPE_FLOAT || fk == cc::AST_TYPE_DOUBLE)) {
        uint32_t x = virbuild_walker_value_get(e, &v, float_type_of(fk));
        value_free(e, &v);
        int rd = x87_object_new(e);
        x87_insn(e, vir::Type::Void, address_of(e, rd), x,
                 vir::x87_operand(vir::X87Op::FromFloat));
        *out = register_value(rd);
        return true;
    }
    cc::ast_qualified_type integer = from;
    if (fs == SOFT_X87)
        integer = to;
    if (!codegen_type_is_integer(c, integer) ||
        codegen_type_is_wide(c, integer) ||
        virbuild_walk_type_size(c, integer) > 8)
        virbuild_fail(e, VIRBUILD_FAILURE(wide_integer));
    int size = virbuild_walk_type_size(c, integer);
    bool sgn = virbuild_walk_type_is_signed(c, integer);
    if (fs == SOFT_X87) {
        /* the width fistp stores, as LLVM's: a signed char or short as
           16 bits, an unsigned one as 32, an unsigned int as 64 (what an
           out-of-range value gives is clang's) */
        uint32_t x, width = 8;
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
uint32_t operand_get(codegen_context *e, SoftKind s, codegen_value *v)
{
    if (s == SOFT_QUAD)
        return quad_get(e, v);
    return half_extend(e, s, half_get(e, v), vir::Type::F32);
}
} // namespace

namespace codegen
{
/* binary128 <-> __int128: __fixtfti, __fixunstfti, __floattitf,
   __floatuntitf, the integer as its two words */
VPRIV codegen_value virbuild_quad_wide_convert(codegen_context *e,
                                               codegen_value v,
                                               cc::ast_qualified_type from,
                                               cc::ast_qualified_type to)
{
    cc::Context *c = e->compile_context;
    int fk = KIND(c, from), tk = KIND(c, to);
    bool to_wide = tk == cc::AST_TYPE_INT128 || tk == cc::AST_TYPE_UINT128;
    if (!to_wide && fk != cc::AST_TYPE_INT128 && fk != cc::AST_TYPE_UINT128)
        virbuild_fail(e, VIRBUILD_FAILURE(wide_integer));
    if (to_wide) {
        int helper = CODEGEN_LIBRARY_FIXUNSTFTI;
        if (tk == cc::AST_TYPE_INT128)
            helper = CODEGEN_LIBRARY_FIXTFTI;
        uint32_t x = quad_get(e, &v);
        return virbuild_wide_helper_call(e, helper, to, from, 1, &x);
    }
    int helper = CODEGEN_LIBRARY_FLOATUNTITF;
    if (fk == cc::AST_TYPE_INT128)
        helper = CODEGEN_LIBRARY_FLOATTITF;
    std::array<uint32_t, 2> words;
    virbuild_wide_unpack(e, v, words.data());
    codegen_value r =
        virbuild_wide_helper_call(e, helper, to, from, 1, words.data());
    uint32_t x = virbuild_register_read(e, r.register_number, vir::Type::I64x2);
    virbuild_tfree(e, r.register_number);
    return quad_object(e, x);
}

VPRIV bool virbuild_type_is_soft_float(codegen_context *e,
                                       cc::ast_qualified_type t)
{
    return soft_kind_of(e, t) != SOFT_NONE;
}

VPRIV codegen_value virbuild_soft_fconst(codegen_context *e, uint64_t bits)
{
    return float_name(
        e, virbuild_constant_integer(e, vir::Type::I32,
                                     static_cast<int64_t>(bits & 0xffff)));
}

VPRIV codegen_value virbuild_soft_fbin(codegen_context *e, int op,
                                       cc::ast_qualified_type t,
                                       codegen_value a, codegen_value b)
{
    SoftKind s = soft_kind_of(e, t);
    int k;
    if (op == lex::LEX_TOKEN_PLUS) {
        k = 0;
    } else if (op == lex::LEX_TOKEN_MINUS) {
        k = 1;
    } else if (op == lex::LEX_TOKEN_STAR) {
        k = 2;
    } else {
        k = 3;
    }
    if (s == SOFT_X87)
        return x87_binary(e, static_cast<uint32_t>(k), a, b);
    uint32_t x = operand_get(e, s, &a), y = operand_get(e, s, &b);
    if (s == SOFT_QUAD) {
        static std::array<const int, 4> helpers = {
            CODEGEN_LIBRARY_ADDTF3, CODEGEN_LIBRARY_SUBTF3,
            CODEGEN_LIBRARY_MULTF3, CODEGEN_LIBRARY_DIVTF3};
        std::array<cc::ast_qualified_type, 2> types = {quad_type(),
                                                       quad_type()};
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

VPRIV codegen_value virbuild_soft_fneg(codegen_context *e,
                                       cc::ast_qualified_type t,
                                       codegen_value a, bool absolute)
{
    SoftKind s = soft_kind_of(e, t);

    if (s == SOFT_QUAD)
        return quad_sign(e, a, absolute);
    if (s == SOFT_X87)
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

VPRIV codegen_value virbuild_soft_fsqrt(codegen_context *e,
                                        cc::ast_qualified_type t,
                                        codegen_value a)
{
    SoftKind s = soft_kind_of(e, t);

    if (s == SOFT_QUAD)
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_floating_type));
    if (s == SOFT_X87)
        return x87_unary(e, vir::x87_operand(vir::X87Op::SquareRoot), a);
    /* (a float's square root rounded again is the half's: 24 >= 2 * 11 + 2) */
    uint32_t x = operand_get(e, s, &a);
    x = virbuild_insn_append(e, vir::Op::Fsqrt, vir::Type::F32, 0, x, 0, 0);
    return float_name(e, half_round(e, s, x, vir::Type::F32));
}

VPRIV codegen_value virbuild_soft_fcmp(codegen_context *e, int op,
                                       cc::ast_qualified_type t,
                                       codegen_value a, codegen_value b)
{
    SoftKind s = soft_kind_of(e, t);
    if (s == SOFT_X87)
        return integer_name(e,
                            x87_result(e,
                                       vir::x87_operand(vir::X87Op::Compare,
                                                        float_condition(e, op)),
                                       vir::Type::I32, a, &b));
    uint32_t x = operand_get(e, s, &a), y = operand_get(e, s, &b);

    if (s == SOFT_QUAD)
        return integer_name(e, quad_compare(e, op, x, y));
    codegen_value fa = float_name(e, x), fb = float_name(e, y);
    return virbuild_fcmp(e, op, primitive(cc::AST_TYPE_FLOAT), fa, fb);
}

/* a conversion with a binary128 or half side (to may be _Bool) */
VPRIV codegen_value virbuild_soft_cvt(codegen_context *e, codegen_value v,
                                      cc::ast_qualified_type from,
                                      cc::ast_qualified_type to)
{
    cc::Context *c = e->compile_context;
    SoftKind fs = soft_kind_of(e, from), ts = soft_kind_of(e, to);
    int fk = KIND(c, from), tk = KIND(c, to);

    /* (Windows x64's long double, x87's by reference: not yet) */
    if (CODEGEN_IS_WIN64(c) &&
        (fk == cc::AST_TYPE_LONG_DOUBLE || tk == cc::AST_TYPE_LONG_DOUBLE))
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_floating_type));
    if (fs == ts && fs != SOFT_NONE && fs != SOFT_QUAD)
        return v;
    codegen_value converted;
    if (x87_convert(e, v, from, to, &converted))
        return converted;
    if (fs == SOFT_X87 || ts == SOFT_X87)
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_floating_type));
    if (fs == SOFT_QUAD && ts == SOFT_QUAD)
        return v;
    if (tk == cc::AST_TYPE_BOOL) {
        if (fs == SOFT_QUAD) { /* (its bits but the sign: a NaN is true) */
            int q = virbuild_toreg(e, &v), w = virbuild_treg(e);
            codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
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
                        lex::LEX_TOKEN_EXCLAMATION_EQUAL, false),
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
                       lex::LEX_TOKEN_EXCLAMATION_EQUAL, false),
                   x, virbuild_constant_integer(e, vir::Type::I32, 0), 0));
    }
    /* binary128 to and from float and double */
    if (fs == SOFT_QUAD &&
        (tk == cc::AST_TYPE_FLOAT || tk == cc::AST_TYPE_DOUBLE ||
         (tk == cc::AST_TYPE_LONG_DOUBLE && ts == SOFT_NONE))) {
        int helper = CODEGEN_LIBRARY_TRUNCTFDF2;
        if (tk == cc::AST_TYPE_FLOAT)
            helper = CODEGEN_LIBRARY_TRUNCTFSF2;
        return float_name(
            e, quad_call(e, helper, to, quad_type(), quad_get(e, &v)));
    }
    if (ts == SOFT_QUAD &&
        (fk == cc::AST_TYPE_FLOAT || fk == cc::AST_TYPE_DOUBLE ||
         (fk == cc::AST_TYPE_LONG_DOUBLE && fs == SOFT_NONE))) {
        int helper = CODEGEN_LIBRARY_EXTENDDFTF2;
        vir::Type ty = vir::Type::F64;
        if (fk == cc::AST_TYPE_FLOAT)
            helper = CODEGEN_LIBRARY_EXTENDSFTF2, ty = vir::Type::F32;
        uint32_t x = virbuild_walker_value_get(e, &v, ty);
        value_free(e, &v);
        bool negated = false;
        uint32_t known = x;
        /* (-1.0: the negation of a constant) */
        if (e->vir_builder->insns[x].insn.op == vir::Op::Fneg &&
            e->vir_builder->insns[x].insn.type == ty)
            known = e->vir_builder->insns[x].insn.a, negated = true;
        const virbuild_preir_insn &k = e->vir_builder->insns[known];
        if (k.insn.op == vir::Op::Fconst && k.block == VIRBUILD_BLOCK_NONE &&
            k.insn.type == ty) {
            double d;
            if (ty == vir::Type::F32) {
                float f;
                uint32_t fb = k.insn.b;
                memcpy(&f, &fb, 4);
                d = f;
            } else {
                uint64_t bits = k.insn.b | static_cast<uint64_t>(k.insn.c)
                                               << 32;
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
    if (fs == SOFT_QUAD && ts != SOFT_NONE)
        return float_name(e, half_from_quad(e, ts, quad_get(e, &v)));
    if (ts == SOFT_QUAD && fs != SOFT_NONE) {
        uint32_t x = half_extend(e, fs, half_get(e, &v), vir::Type::F32);
        return quad_object(e, quad_call(e, CODEGEN_LIBRARY_EXTENDSFTF2,
                                        quad_type(),
                                        primitive(cc::AST_TYPE_FLOAT), x));
    }
    /* halves and float, double, the other half */
    if (fs != SOFT_NONE && codegen_type_is_float(c, to) && ts == SOFT_NONE) {
        vir::Type ty = float_type_of(tk);
        if (tk == cc::AST_TYPE_LONG_DOUBLE)
            ty = vir::Type::F64;
        return float_name(e, half_extend(e, fs, half_get(e, &v), ty));
    }
    if (ts != SOFT_NONE && codegen_type_is_float(c, from)) {
        uint32_t x;
        vir::Type ty = vir::Type::F32;
        if (fs != SOFT_NONE) {
            x = half_extend(e, fs, half_get(e, &v), ty);
        } else {
            ty = float_type_of(fk);
            if (fk == cc::AST_TYPE_LONG_DOUBLE)
                ty = vir::Type::F64;
            x = virbuild_walker_value_get(e, &v, ty);
            value_free(e, &v);
        }
        return float_name(e, half_round(e, ts, x, ty));
    }
    /* integers: a half through float (exact one way; rounded twice the
       other, as clang's promotion), binary128 by the runtime */
    if (fs == SOFT_HALF || fs == SOFT_BFLOAT) {
        codegen_value f =
            float_name(e, half_extend(e, fs, half_get(e, &v), vir::Type::F32));
        return virbuild_cvt(e, f, primitive(cc::AST_TYPE_FLOAT), to);
    }
    if (ts == SOFT_HALF || ts == SOFT_BFLOAT) {
        codegen_value f =
            virbuild_cvt(e, v, from, primitive(cc::AST_TYPE_FLOAT));
        uint32_t x = virbuild_walker_value_get(e, &f, vir::Type::F32);
        value_free(e, &f);
        return float_name(e, half_round(e, ts, x, vir::Type::F32));
    }
    cc::ast_qualified_type integer = from;
    if (fs == SOFT_QUAD)
        integer = to;
    if (codegen_type_is_wide(c, integer) ||
        virbuild_walk_type_size(c, integer) > 8)
        return virbuild_quad_wide_convert(e, v, from, to);
    if (fs == SOFT_QUAD) {
        int size = virbuild_walk_type_size(c, to);
        bool sgn = virbuild_walk_type_is_signed(c, to);
        int helper;
        cc::ast_qualified_type rt = primitive(cc::AST_TYPE_LONG);
        if (size == 8) {
            if (sgn) {
                helper = CODEGEN_LIBRARY_FIXTFDI;
            } else {
                helper = CODEGEN_LIBRARY_FIXUNSTFDI;
            }
        } else if (size == 4 && !sgn) {
            helper = CODEGEN_LIBRARY_FIXUNSTFSI;
            rt = primitive(cc::AST_TYPE_UNSIGNED_INT);
        } else {
            helper = CODEGEN_LIBRARY_FIXTFSI;
            rt = primitive(cc::AST_TYPE_INT);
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
        if (v.kind == CODEGEN_VALUE_CONSTANT && size <= 8) {
            i128 k = v.integer;
            if (size < 8) {
                int shift = 128 - 8 * size;
                if (sgn)
                    k = static_cast<i128>(static_cast<u128>(k) << shift) >>
                        shift;
                else
                    k = static_cast<i128>((static_cast<u128>(k) << shift) >>
                                          shift);
            } else if (sgn) {
                k = static_cast<int64_t>(k);
            } else {
                k = static_cast<i128>(static_cast<uint64_t>(k));
            }
            return quad_constant(e, common::softfloat_of_integer(k, sgn));
        }
        int r = virbuild_toreg(e, &v);
        int helper;
        cc::ast_qualified_type at;
        uint32_t x;

        if (size < 8)
            virbuild_ext(e, r, size, sgn);
        if (size == 8) {
            if (sgn) {
                helper = CODEGEN_LIBRARY_FLOATDITF;
                at = primitive(cc::AST_TYPE_LONG);
            } else {
                helper = CODEGEN_LIBRARY_FLOATUNDITF;
                at = primitive(cc::AST_TYPE_UNSIGNED_LONG);
            }
            x = virbuild_register_read(e, r, vir::Type::I64);
        } else if (size == 4 && !sgn) {
            helper = CODEGEN_LIBRARY_FLOATUNSITF;
            at = primitive(cc::AST_TYPE_UNSIGNED_INT);
            x = virbuild_register_read(e, r, vir::Type::I64);
        } else {
            helper = CODEGEN_LIBRARY_FLOATSITF;
            at = primitive(cc::AST_TYPE_INT);
            x = virbuild_register_read(e, r, vir::Type::I64);
        }
        virbuild_tfree(e, r);
        return quad_object(e, quad_call(e, helper, quad_type(), at, x));
    }
}
} // namespace codegen
