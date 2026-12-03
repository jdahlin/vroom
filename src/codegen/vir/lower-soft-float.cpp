/* The floating types VIR has no type of (SPEC-vir.md 7.6): IEEE binary128
 * (long double on arm64 Linux, __float128), whose value is the walker's
 * 16-byte object and whose arithmetic is the runtime's (__addtf3, ...), and
 * the halves (_Float16, __bf16), an i32 with the bits in its low 16 (the rest
 * zero), whose arithmetic is float's: converted, computed, rounded back, as
 * clang does without FEAT_FP16. */
#include "common/literal.h"
#include "common/softfloat.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

namespace codegen
{
VPRIV uint32_t virbuild_helper_call(codegen_context *e, int helper,
                                    cc::ast_qualified_type rt,
                                    const cc::ast_qualified_type *types,
                                    const uint32_t *values, int n);
} // namespace codegen

namespace
{
enum SoftKind {
    SOFT_NONE,   /* float or double: VIR's own */
    SOFT_QUAD,   /* IEEE binary128 */
    SOFT_HALF,   /* _Float16 */
    SOFT_BFLOAT, /* __bf16 */
};

SoftKind soft_kind_of(codegen_context *e, cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    int k = KIND(c, t);

    if (k == cc::AST_TYPE_FLOAT16)
        return SOFT_HALF;
    if (k == cc::AST_TYPE_BFLOAT16)
        return SOFT_BFLOAT;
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
    uint32_t x = virbuild_vector_load(e, vir::VIR_TYPE_I64X2, 8, q, 0);

    virbuild_tfree(e, q);
    return x;
}

/* x, an i64x2, in a new 16-byte object: its address */
codegen_value quad_object(codegen_context *e, uint32_t x)
{
    codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                         .align = 16,
                         .offset = virbuild_walk_slot_temporary(e, 16, 16)};

    virbuild_vector_store(e, x, vir::VIR_TYPE_I64X2, &at);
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
   else flip), in a new object */
codegen_value quad_sign(codegen_context *e, codegen_value a, bool clear)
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
    uint32_t x = virbuild_register_read(e, w, vir::VIR_TYPE_I64);
    if (clear) {
        x = virbuild_insn_append(
            e, vir::VIR_OP_AND, vir::VIR_TYPE_I64, 0, x,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, INT64_MAX), 0);
    } else {
        x = virbuild_insn_append(
            e, vir::VIR_OP_XOR, vir::VIR_TYPE_I64, 0, x,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, INT64_MIN), 0);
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
    r = virbuild_value_convert(e, r, vir::VIR_TYPE_I32);
    return virbuild_insn_append(
        e, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32,
        virbuild_integer_condition_code(op, true), r,
        virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0), 0);
}

/* x op y on binary128 values as 0 or 1 (false when unordered, but for !=) */
uint32_t quad_compare(codegen_context *e, int op, uint32_t x, uint32_t y)
{
    cc::ast_qualified_type types[2] = {quad_type(), quad_type()};
    uint32_t values[2] = {x, y};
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
        return virbuild_insn_append(e, vir::VIR_OP_OR, vir::VIR_TYPE_I32, 0, lt,
                                    gt, 0);
    }
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_float_comparison));
    }
    return helper_result_test(
        e, codegen::virbuild_helper_call(e, helper, it, types, values, 2),
        test);
}

/* ---- halves ---- */

uint32_t half_get(codegen_context *e, codegen_value *v)
{
    uint32_t x = virbuild_walker_value_get(e, v, vir::VIR_TYPE_I32);

    value_free(e, v);
    return x;
}

/* the low 16 bits of x (an i32) */
uint32_t half_bits(codegen_context *e, uint32_t x)
{
    return virbuild_insn_append(
        e, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0, x,
        virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0xffff), 0);
}

/* a half helper's argument or result: its bits in an f32's */
uint32_t half_as_float_bits(codegen_context *e, uint32_t x)
{
    return virbuild_insn_append(e, vir::VIR_OP_BITCAST, vir::VIR_TYPE_F32, 0, x,
                                0, 0);
}
uint32_t half_from_float_bits(codegen_context *e, uint32_t x)
{
    return half_bits(e, virbuild_insn_append(e, vir::VIR_OP_BITCAST,
                                             vir::VIR_TYPE_I32, 0, x, 0, 0));
}

uint32_t float_type_of(int k)
{
    if (k == cc::AST_TYPE_FLOAT)
        return vir::VIR_TYPE_F32;
    return vir::VIR_TYPE_F64;
}

/* the half x (kind s) exactly as a float of VIR type ty */
uint32_t half_extend(codegen_context *e, SoftKind s, uint32_t x, uint32_t ty)
{
    if (s == SOFT_BFLOAT) { /* its bits are a float's high half */
        x = virbuild_insn_append(
            e, vir::VIR_OP_SHL, vir::VIR_TYPE_I32, 0, x,
            virbuild_constant_integer(e, vir::VIR_TYPE_I32, 16), 0);
        x = virbuild_insn_append(e, vir::VIR_OP_BITCAST, vir::VIR_TYPE_F32, 0,
                                 x, 0, 0);
    } else if (CODEGEN_IS_X64(e->compile_context)) {
        cc::ast_qualified_type t = primitive(cc::AST_TYPE_FLOAT16);
        uint32_t b = half_as_float_bits(e, x);
        x = codegen::virbuild_helper_call(e, CODEGEN_LIBRARY_EXTENDHFSF2,
                                          primitive(cc::AST_TYPE_FLOAT), &t, &b,
                                          1);
    } else {
        return virbuild_insn_append(e, vir::VIR_OP_HEXT, ty, 0, x, 0, 0);
    }
    if (ty == vir::VIR_TYPE_F64)
        x = virbuild_insn_append(e, vir::VIR_OP_FEXT, vir::VIR_TYPE_F64, 0, x,
                                 0, 0);
    return x;
}

/* the float x (VIR type ty) rounded to a half of kind s */
uint32_t half_round(codegen_context *e, SoftKind s, uint32_t x, uint32_t ty)
{
    cc::ast_qualified_type t = primitive(cc::AST_TYPE_FLOAT);
    if (ty == vir::VIR_TYPE_F64)
        t = primitive(cc::AST_TYPE_DOUBLE);
    if (s == SOFT_HALF && !CODEGEN_IS_X64(e->compile_context))
        return virbuild_insn_append(e, vir::VIR_OP_HTRUNC, vir::VIR_TYPE_I32, 0,
                                    x, 0, 0);
    int helper;
    cc::ast_qualified_type rt;
    if (s == SOFT_HALF) {
        rt = primitive(cc::AST_TYPE_FLOAT16);
        if (ty == vir::VIR_TYPE_F64) {
            helper = CODEGEN_LIBRARY_TRUNCDFHF2;
        } else {
            helper = CODEGEN_LIBRARY_TRUNCSFHF2;
        }
    } else {
        rt = primitive(cc::AST_TYPE_BFLOAT16);
        if (ty == vir::VIR_TYPE_F64) {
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

/* an operand of type t as an f32 (a half), f64 or i64x2 (binary128): what the
   arithmetic of kind s computes in */
uint32_t operand_get(codegen_context *e, SoftKind s, codegen_value *v)
{
    if (s == SOFT_QUAD)
        return quad_get(e, v);
    return half_extend(e, s, half_get(e, v), vir::VIR_TYPE_F32);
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
    uint32_t words[2];
    virbuild_wide_unpack(e, v, words);
    codegen_value r = virbuild_wide_helper_call(e, helper, to, from, 1, words);
    uint32_t x =
        virbuild_register_read(e, r.register_number, vir::VIR_TYPE_I64X2);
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
        e, virbuild_constant_integer(e, vir::VIR_TYPE_I32,
                                     static_cast<int64_t>(bits & 0xffff)));
}

VPRIV codegen_value virbuild_soft_fbin(codegen_context *e, int op,
                                       cc::ast_qualified_type t,
                                       codegen_value a, codegen_value b)
{
    SoftKind s = soft_kind_of(e, t);
    uint32_t x = operand_get(e, s, &a), y = operand_get(e, s, &b);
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
    if (s == SOFT_QUAD) {
        static const int helpers[4] = {
            CODEGEN_LIBRARY_ADDTF3, CODEGEN_LIBRARY_SUBTF3,
            CODEGEN_LIBRARY_MULTF3, CODEGEN_LIBRARY_DIVTF3};
        cc::ast_qualified_type types[2] = {quad_type(), quad_type()};
        uint32_t values[2] = {x, y};
        return quad_object(e, virbuild_helper_call(e, helpers[k], quad_type(),
                                                   types, values, 2));
    }
    uint32_t v =
        virbuild_insn_append(e, vir::VIR_OP_FADD + static_cast<uint32_t>(k),
                             vir::VIR_TYPE_F32, 0, x, y, 0);
    return float_name(e, half_round(e, s, v, vir::VIR_TYPE_F32));
}

VPRIV codegen_value virbuild_soft_fneg(codegen_context *e,
                                       cc::ast_qualified_type t,
                                       codegen_value a, bool absolute)
{
    SoftKind s = soft_kind_of(e, t);

    if (s == SOFT_QUAD)
        return quad_sign(e, a, absolute);
    uint32_t x = half_get(e, &a);
    if (absolute) {
        x = virbuild_insn_append(
            e, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0, x,
            virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0x7fff), 0);
    } else {
        x = virbuild_insn_append(
            e, vir::VIR_OP_XOR, vir::VIR_TYPE_I32, 0, x,
            virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0x8000), 0);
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
    /* (a float's square root rounded again is the half's: 24 >= 2 * 11 + 2) */
    uint32_t x = operand_get(e, s, &a);
    x = virbuild_insn_append(e, vir::VIR_OP_FSQRT, vir::VIR_TYPE_F32, 0, x, 0,
                             0);
    return float_name(e, half_round(e, s, x, vir::VIR_TYPE_F32));
}

VPRIV codegen_value virbuild_soft_fcmp(codegen_context *e, int op,
                                       cc::ast_qualified_type t,
                                       codegen_value a, codegen_value b)
{
    SoftKind s = soft_kind_of(e, t);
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

    /* (x86-64's long double is x87's: no VIR type yet) */
    if (CODEGEN_IS_X64(c) &&
        (fk == cc::AST_TYPE_LONG_DOUBLE || tk == cc::AST_TYPE_LONG_DOUBLE))
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_floating_type));
    if (fs == ts && fs != SOFT_NONE && fs != SOFT_QUAD)
        return v;
    if (fs == SOFT_QUAD && ts == SOFT_QUAD)
        return v;
    if (tk == cc::AST_TYPE_BOOL) {
        if (fs == SOFT_QUAD) { /* (its bits but the sign: a NaN is true) */
            int q = virbuild_toreg(e, &v), w = virbuild_treg(e);
            codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
                                 .register_number = static_cast<uint8_t>(q),
                                 .align = 8};
            virbuild_load(e, w, &at, 8, false);
            uint32_t lo = virbuild_register_read(e, w, vir::VIR_TYPE_I64);
            at.offset = 8;
            virbuild_load(e, w, &at, 8, false);
            uint32_t hi = virbuild_insn_append(
                e, vir::VIR_OP_SHL, vir::VIR_TYPE_I64, 0,
                virbuild_register_read(e, w, vir::VIR_TYPE_I64),
                virbuild_constant_integer(e, vir::VIR_TYPE_I64, 1), 0);
            virbuild_tfree(e, w);
            virbuild_tfree(e, q);
            uint32_t bits = virbuild_insn_append(
                e, vir::VIR_OP_OR, vir::VIR_TYPE_I64, 0, lo, hi, 0);
            return integer_name(
                e, virbuild_insn_append(
                       e, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32,
                       virbuild_integer_condition_code(
                           lex::LEX_TOKEN_EXCLAMATION_EQUAL, false),
                       bits, virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0),
                       0));
        }
        /* (a NaN is true, as either zero is false) */
        uint32_t x = virbuild_insn_append(
            e, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0, half_get(e, &v),
            virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0x7fff), 0);
        return integer_name(
            e, virbuild_insn_append(
                   e, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32,
                   virbuild_integer_condition_code(
                       lex::LEX_TOKEN_EXCLAMATION_EQUAL, false),
                   x, virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0), 0));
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
        uint32_t ty = vir::VIR_TYPE_F64;
        if (fk == cc::AST_TYPE_FLOAT)
            helper = CODEGEN_LIBRARY_EXTENDSFTF2, ty = vir::VIR_TYPE_F32;
        uint32_t x = virbuild_walker_value_get(e, &v, ty);
        value_free(e, &v);
        bool negated = false;
        uint32_t known = x;
        /* (-1.0: the negation of a constant) */
        if (e->vir_builder->insns[x].insn.op == vir::VIR_OP_FNEG &&
            e->vir_builder->insns[x].insn.type == ty)
            known = e->vir_builder->insns[x].insn.a, negated = true;
        const virbuild_preir_insn &k = e->vir_builder->insns[known];
        if (k.insn.op == vir::VIR_OP_FCONST && k.block == VIRBUILD_BLOCK_NONE &&
            k.insn.type == ty) {
            double d;
            if (ty == vir::VIR_TYPE_F32) {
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
            if (!__builtin_isnan(d))
                return quad_constant(e, common::softfloat_of_double(d));
        }
        return quad_object(e, quad_call(e, helper, quad_type(), from, x));
    }
    /* binary128 and halves */
    if (fs == SOFT_QUAD && ts != SOFT_NONE)
        return float_name(e, half_from_quad(e, ts, quad_get(e, &v)));
    if (ts == SOFT_QUAD && fs != SOFT_NONE) {
        uint32_t x = half_extend(e, fs, half_get(e, &v), vir::VIR_TYPE_F32);
        return quad_object(e, quad_call(e, CODEGEN_LIBRARY_EXTENDSFTF2,
                                        quad_type(),
                                        primitive(cc::AST_TYPE_FLOAT), x));
    }
    /* halves and float, double, the other half */
    if (fs != SOFT_NONE && codegen_type_is_float(c, to) && ts == SOFT_NONE) {
        uint32_t ty = float_type_of(tk);
        if (tk == cc::AST_TYPE_LONG_DOUBLE)
            ty = vir::VIR_TYPE_F64;
        return float_name(e, half_extend(e, fs, half_get(e, &v), ty));
    }
    if (ts != SOFT_NONE && codegen_type_is_float(c, from)) {
        uint32_t x;
        uint32_t ty = vir::VIR_TYPE_F32;
        if (fs != SOFT_NONE) {
            x = half_extend(e, fs, half_get(e, &v), ty);
        } else {
            ty = float_type_of(fk);
            if (fk == cc::AST_TYPE_LONG_DOUBLE)
                ty = vir::VIR_TYPE_F64;
            x = virbuild_walker_value_get(e, &v, ty);
            value_free(e, &v);
        }
        return float_name(e, half_round(e, ts, x, ty));
    }
    /* integers: a half through float (exact one way; rounded twice the
       other, as clang's promotion), binary128 by the runtime */
    if (fs == SOFT_HALF || fs == SOFT_BFLOAT) {
        codegen_value f = float_name(
            e, half_extend(e, fs, half_get(e, &v), vir::VIR_TYPE_F32));
        return virbuild_cvt(e, f, primitive(cc::AST_TYPE_FLOAT), to);
    }
    if (ts == SOFT_HALF || ts == SOFT_BFLOAT) {
        codegen_value f =
            virbuild_cvt(e, v, from, primitive(cc::AST_TYPE_FLOAT));
        uint32_t x = virbuild_walker_value_get(e, &f, vir::VIR_TYPE_F32);
        value_free(e, &f);
        return float_name(e, half_round(e, ts, x, vir::VIR_TYPE_F32));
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
                e, r, virbuild_value_convert(e, x, vir::VIR_TYPE_I32));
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
            x = virbuild_register_read(e, r, vir::VIR_TYPE_I64);
        } else if (size == 4 && !sgn) {
            helper = CODEGEN_LIBRARY_FLOATUNSITF;
            at = primitive(cc::AST_TYPE_UNSIGNED_INT);
            x = virbuild_register_read(e, r, vir::VIR_TYPE_I64);
        } else {
            helper = CODEGEN_LIBRARY_FLOATSITF;
            at = primitive(cc::AST_TYPE_INT);
            x = virbuild_register_read(e, r, vir::VIR_TYPE_I64);
        }
        virbuild_tfree(e, r);
        return quad_object(e, quad_call(e, helper, quad_type(), at, x));
    }
}
} // namespace codegen
