/* vcc code generator: floating point (long double through libcalls) */
#include "../../../codegen/codegen-internal.h"
#include "common/softfloat.h"

enum { FV0 = 16, FV1 = 17 };

VPRIV int fpk(codegen_context *e, cc::ast_qualified_type t)
{
    uint64_t sz = codegen_type_size(e->compile_context, t);

    if (sz != 2 && sz != 4 && sz != 8)
        codegen_fatal_report(e, e->current_location,
                             "%s floating point is not supported",
                             sz == 2 ? "16-bit" : "128-bit");
    return sz == 8;
}

static double f_val(int d, i128 bits)
{
    if (d) {
        uint64_t u = static_cast<uint64_t>(bits);
        double x;

        memcpy(&x, &u, 8);
        return x;
    } else {
        uint32_t u = static_cast<uint32_t>(bits);
        float x;

        memcpy(&x, &u, 4);
        return x;
    }
}

VPRIV codegen_value f_const(int d, double x)
{
    if (d) {
        uint64_t u;

        memcpy(&u, &x, 8);
        return codegen_value_constant(static_cast<i128>(u));
    } else {
        float f = static_cast<float>(x);
        uint32_t u;

        memcpy(&u, &f, 4);
        return codegen_value_constant(static_cast<i128>(u));
    }
}

/* v into FP register vr */
static void f_load(codegen_context *e, int d, int vr, codegen_value *v)
{
    int r = toreg(e, v);

    a64_record_emit_word(e, a64_word_fmov_to_vector(d, vr, r));
}

/* an FP value of sz bytes (4, 8, 16) between v<vr> and memory at base + off, through x16 */
VPRIV void vr_store(codegen_context *e, int sz, int vr, int base, int64_t off)
{
    a64_record_emit_word(e, a64_word_fmov_from_vector(sz >= 8, R_X16, vr));
    int selected;
    if (sz >= 8) {
        selected = 3;
    } else if (sz == 2) {
        selected = 1;
    } else {
        selected = 2;
    }
    a64_record_emit_memory(e, A64_OP_ST, selected, 0, R_X16, base, off);
    if (sz == 16) {
        a64_record_emit_word(e, a64_word_fmov_high_from_vector(R_X16, vr));
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, R_X16, base, off + 8);
    }
}
VPRIV void vr_load(codegen_context *e, int sz, int vr, int base, int64_t off)
{
    int selected;
    if (sz >= 8) {
        selected = 3;
    } else if (sz == 2) {
        selected = 1;
    } else {
        selected = 2;
    }
    a64_record_emit_memory(e, A64_OP_LD, selected, 0, R_X16, base, off);
    a64_record_emit_word(e, a64_word_fmov_to_vector(sz >= 8, vr, R_X16));
    if (sz == 16) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, R_X16, base, off + 8);
        a64_record_emit_word(e, a64_word_fmov_high_to_vector(vr, R_X16));
    }
}

/* host side: binary128 bits of a double (exact), and back (nearest) */
VPRIV i128 ld_of_d(double x)
{
    return static_cast<i128>(common::softfloat_of_double(x));
}
static double ld_to_d(i128 b)
{
    u128 u = static_cast<u128>(b), m = u & ((static_cast<u128>(1) << 112) - 1);
    int ex = static_cast<int>(u >> 112) & 0x7fff;
    double x;

    if (ex == 0x7fff) {
        if (m) {
            x = __builtin_nan("");
        } else {
            x = __builtin_inf();
        }
    } else
        x = __builtin_ldexp(
            static_cast<double>(m | (ex ? static_cast<u128>(1) << 112 : 0)),
            (ex ? ex : 1) - 16383 - 112);
    if (u >> 127) {
        return -x;
    } else {
        return x;
    }
}

/* a floating constant of type t */
VPRIV codegen_value f_const_t(codegen_context *e, cc::ast_qualified_type t,
                              double x)
{
    if (KIND(e->compile_context, t) == cc::AST_TYPE_BFLOAT16)
        return codegen_value_constant(
            common::softfloat_to_bfloat16(common::softfloat_of_double(x)));
    if (KIND(e->compile_context, t) == cc::AST_TYPE_FLOAT16)
        return codegen_value_constant(
            common::softfloat_to_half(common::softfloat_of_double(x)));
    if (codegen_type_is_long_double(e->compile_context, t))
        return codegen_value_constant(ld_of_d(x));
    return f_const(fpk(e, t), x);
}

/* a folded floating constant of type t: binary128 values keep their bits */
VPRIV codegen_value f_const_cv(codegen_context *e, cc::ast_qualified_type t,
                               const cc::Value *cv)
{
    if (codegen_type_is_long_double(e->compile_context, t))
        return codegen_value_constant(cv->ld ? static_cast<i128>(cv->q)
                                             : ld_of_d(cv->f));
    if (cv->ld && common::softfloat_is_nan(cv->q)) {
        int sz = static_cast<int>(codegen_type_size(e->compile_context, t));
        return codegen_value_constant(common::softfloat_nan_storage(
            cv->q,
            KIND(e->compile_context, t) == cc::AST_TYPE_BFLOAT16 ? 7
            : sz == 2                                            ? 10
            : sz == 4                                            ? 23
                                                                 : 52,
            KIND(e->compile_context, t) == cc::AST_TYPE_BFLOAT16 ? 8
            : sz == 2                                            ? 5
            : sz == 4                                            ? 8
                                                                 : 11));
    }
    return f_const_t(e, t, cv->f);
}

static codegen_value ld_call(codegen_context *e, int fn, codegen_value *v,
                             cc::ast_qualified_type *t, int n,
                             cc::ast_qualified_type rty)
{
    return call_named(e, CODEGEN_FIXED_REFERENCE(fn), v, t, n, rty, false);
}

VPRIV codegen_value ld_compare(codegen_context *e, int op,
                               cc::ast_qualified_type t, codegen_value a,
                               codegen_value b)
{
    codegen_value v[2] = {a, b};
    cc::ast_qualified_type ts[2] = {t, t};
    int fn, cond, r;
    codegen_value res;

    switch (op) {
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        fn = CODEGEN_LIBRARY_EQTF2, cond = A64_CONDITION_EQ;
        break;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        fn = CODEGEN_LIBRARY_NETF2, cond = A64_CONDITION_NE;
        break;
    case lex::LEX_TOKEN_LESS:
        fn = CODEGEN_LIBRARY_LTTF2, cond = A64_CONDITION_LT;
        break;
    case lex::LEX_TOKEN_LESS_EQUAL:
        fn = CODEGEN_LIBRARY_LETF2, cond = A64_CONDITION_LE;
        break;
    case lex::LEX_TOKEN_GREATER:
        fn = CODEGEN_LIBRARY_GTTF2, cond = A64_CONDITION_GT;
        break;
    case lex::LEX_TOKEN_GREATER_EQUAL:
        fn = CODEGEN_LIBRARY_GETF2, cond = A64_CONDITION_GE;
        break;
    default:
        codegen_fatal_report(e, e->current_location,
                             "unsupported floating point comparison");
    }
    res = ld_call(e, fn, v, ts, 2, codegen_type_primitive(cc::AST_TYPE_INT));
    r = toreg(e, &res);
    a64_record_emit_immediate(e, A64_OP_SUBSI, 0, ZR, r, 0);
    a64_record_emit_condition_set(e, r, cond);
    return codegen_value_register(r);
}

VPRIV codegen_value f_arith(codegen_context *e, int op,
                            cc::ast_qualified_type ty, codegen_value a,
                            codegen_value b)
{
    int d, ra;
    uint32_t w;

    if (KIND(e->compile_context, ty) == cc::AST_TYPE_FLOAT16 ||
        KIND(e->compile_context, ty) == cc::AST_TYPE_BFLOAT16) {
        a = f_cast(e, a, ty, codegen_type_primitive(cc::AST_TYPE_FLOAT));
        b = f_cast(e, b, ty, codegen_type_primitive(cc::AST_TYPE_FLOAT));
        return f_cast(
            e, f_arith(e, op, codegen_type_primitive(cc::AST_TYPE_FLOAT), a, b),
            codegen_type_primitive(cc::AST_TYPE_FLOAT), ty);
    }
    if (codegen_type_is_long_double(e->compile_context, ty)) {
        codegen_value v[2] = {a, b};
        cc::ast_qualified_type ts[2] = {ty, ty};
        int fn;
        if (op == lex::LEX_TOKEN_PLUS) {
            fn = CODEGEN_LIBRARY_ADDTF3;
        } else if (op == lex::LEX_TOKEN_MINUS) {
            fn = CODEGEN_LIBRARY_SUBTF3;
        } else if (op == lex::LEX_TOKEN_STAR) {
            fn = CODEGEN_LIBRARY_MULTF3;
        } else {
            fn = CODEGEN_LIBRARY_DIVTF3;
        }

        if (op != lex::LEX_TOKEN_PLUS && op != lex::LEX_TOKEN_MINUS &&
            op != lex::LEX_TOKEN_STAR && op != lex::LEX_TOKEN_SLASH)
            codegen_fatal_report(e, e->current_location,
                                 "unsupported floating point operator");
        return ld_call(e, fn, v, ts, 2, ty);
    }
    d = fpk(e, ty);
    if (a.kind == CODEGEN_VALUE_CONSTANT && b.kind == CODEGEN_VALUE_CONSTANT) {
        double x = f_val(d, a.integer), y = f_val(d, b.integer);

        switch (op) {
        case lex::LEX_TOKEN_PLUS: {
            double selected;
            if (d) {
                selected = x + y;
            } else {
                selected = static_cast<double>(static_cast<float>(x) +
                                               static_cast<float>(y));
            }
            return f_const(d, selected);
        }
        case lex::LEX_TOKEN_MINUS: {
            double selected_2;
            if (d) {
                selected_2 = x - y;
            } else {
                selected_2 = static_cast<double>(static_cast<float>(x) -
                                                 static_cast<float>(y));
            }
            return f_const(d, selected_2);
        }
        case lex::LEX_TOKEN_STAR: {
            double selected_3;
            if (d) {
                selected_3 = x * y;
            } else {
                selected_3 = static_cast<double>(static_cast<float>(x) *
                                                 static_cast<float>(y));
            }
            return f_const(d, selected_3);
        }
        case lex::LEX_TOKEN_SLASH: {
            double selected_4;
            if (d) {
                selected_4 = x / y;
            } else {
                selected_4 = static_cast<double>(static_cast<float>(x) /
                                                 static_cast<float>(y));
            }
            return f_const(d, selected_4);
        }
        }
    }
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        w = 0x1e202800u;
        break;
    case lex::LEX_TOKEN_MINUS:
        w = 0x1e203800u;
        break;
    case lex::LEX_TOKEN_STAR:
        w = 0x1e200800u;
        break;
    case lex::LEX_TOKEN_SLASH:
        w = 0x1e201800u;
        break;
    default:
        codegen_fatal_report(e, e->current_location,
                             "unsupported floating point operator");
    }
    f_load(e, d, FV0, &a);
    f_load(e, d, FV1, &b);
    val_free(e, &b);
    ra = a.register_number;
    a64_record_emit_word(e, w | static_cast<unsigned>(d) << 22 | FV1 << 16 |
                                FV0 << 5 | FV0);
    a64_record_emit_word(e, a64_word_fmov_from_vector(d, ra, FV0));
    return a;
}

/* fcmp a, b (b none: #0.0); the condition for op */
VPRIV int f_cmp(codegen_context *e, int op, int d, codegen_value *a,
                codegen_value *b)
{
    f_load(e, d, FV0, a);
    if (b) {
        f_load(e, d, FV1, b);
        a64_record_emit_word(e, 0x1e202000u | static_cast<unsigned>(d) << 22 |
                                    FV1 << 16 | FV0 << 5);
    } else {
        a64_record_emit_word(e, 0x1e202008u | static_cast<unsigned>(d) << 22 |
                                    FV0 << 5);
    }
    switch (op) {
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        return A64_CONDITION_EQ;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        return A64_CONDITION_NE; /* true when unordered */
    case lex::LEX_TOKEN_LESS:
        return A64_CONDITION_MI;
    case lex::LEX_TOKEN_LESS_EQUAL:
        return A64_CONDITION_LS;
    case lex::LEX_TOKEN_GREATER:
        return A64_CONDITION_GT;
    case lex::LEX_TOKEN_GREATER_EQUAL:
        return A64_CONDITION_GE;
    }
    codegen_fatal_report(e, e->current_location,
                         "unsupported floating point comparison");
}

VPRIV codegen_value f_compare(codegen_context *e, int op,
                              cc::ast_qualified_type t, codegen_value a,
                              codegen_value b)
{
    int d, cond;

    if (KIND(e->compile_context, t) == cc::AST_TYPE_FLOAT16 ||
        KIND(e->compile_context, t) == cc::AST_TYPE_BFLOAT16) {
        a = f_cast(e, a, t, codegen_type_primitive(cc::AST_TYPE_FLOAT));
        b = f_cast(e, b, t, codegen_type_primitive(cc::AST_TYPE_FLOAT));
        return f_compare(e, op, codegen_type_primitive(cc::AST_TYPE_FLOAT), a,
                         b);
    }
    if (codegen_type_is_long_double(e->compile_context, t))
        return ld_compare(e, op, t, a, b);
    d = fpk(e, t);

    if (a.kind == CODEGEN_VALUE_CONSTANT && b.kind == CODEGEN_VALUE_CONSTANT) {
        double x = f_val(d, a.integer), y = f_val(d, b.integer);

        switch (op) {
        case lex::LEX_TOKEN_EQUAL_EQUAL:
            return codegen_value_constant(x == y);
        case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
            return codegen_value_constant(x != y);
        case lex::LEX_TOKEN_LESS:
            return codegen_value_constant(x < y);
        case lex::LEX_TOKEN_LESS_EQUAL:
            return codegen_value_constant(x <= y);
        case lex::LEX_TOKEN_GREATER:
            return codegen_value_constant(x > y);
        case lex::LEX_TOKEN_GREATER_EQUAL:
            return codegen_value_constant(x >= y);
        }
    }
    cond = f_cmp(e, op, d, &a, &b);
    val_free(e, &b);
    a64_record_emit_condition_set(e, a.register_number, cond);
    return codegen_value_register(a.register_number);
}

/* x != 0.0 as 0/1 (NaN is true, -0.0 false) */
VPRIV codegen_value f_tobool(codegen_context *e, codegen_value v,
                             cc::ast_qualified_type t)
{
    int d;

    if (KIND(e->compile_context, t) == cc::AST_TYPE_FLOAT16 ||
        KIND(e->compile_context, t) == cc::AST_TYPE_BFLOAT16)
        return f_tobool(
            e, f_cast(e, v, t, codegen_type_primitive(cc::AST_TYPE_FLOAT)),
            codegen_type_primitive(cc::AST_TYPE_FLOAT));

    if (codegen_type_is_long_double(e->compile_context, t)) {
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return codegen_value_constant((static_cast<u128>(v.integer) << 1) !=
                                          0);
        return ld_compare(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, t, v,
                          codegen_value_constant(0));
    }
    d = fpk(e, t);

    if (v.kind == CODEGEN_VALUE_CONSTANT)
        return codegen_value_constant(f_val(d, v.integer) != 0);
    f_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, d, &v, nullptr);
    a64_record_emit_condition_set(e, v.register_number, A64_CONDITION_NE);
    return v;
}

VPRIV codegen_value f_neg(codegen_context *e, codegen_value v,
                          cc::ast_qualified_type t)
{
    int d;

    if (KIND(e->compile_context, t) == cc::AST_TYPE_FLOAT16 ||
        KIND(e->compile_context, t) == cc::AST_TYPE_BFLOAT16) {
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return codegen_value_constant(v.integer ^ 0x8000);
        toreg(e, &v);
        a64_record_emit_immediate(e, A64_OP_EORI, 0, v.register_number,
                                  v.register_number, 0x8000);
        return v;
    }

    if (codegen_type_is_long_double(e->compile_context, t)) {
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return codegen_value_constant(static_cast<i128>(
                static_cast<u128>(v.integer) ^ static_cast<u128>(1) << 127));
        toreg2(e, &v, false);
        a64_record_emit_immediate(e, A64_OP_EORI, 1, v.register_high,
                                  v.register_high,
                                  static_cast<int64_t>(0x8000000000000000ULL));
        return v;
    }
    d = fpk(e, t);

    if (v.kind == CODEGEN_VALUE_CONSTANT)
        return f_const(d, -f_val(d, v.integer));
    f_load(e, d, FV0, &v);
    a64_record_emit_word(e, 0x1e214000u | static_cast<unsigned>(d) << 22 |
                                FV0 << 5 | FV0);
    a64_record_emit_word(e,
                         a64_word_fmov_from_vector(d, v.register_number, FV0));
    return v;
}

/* conversions to and from long double (one side is long double, the other not bool) */
VPRIV codegen_value ld_cast(codegen_context *e, codegen_value v,
                            cc::ast_qualified_type from,
                            cc::ast_qualified_type to)
{
    cc::Context *c = e->compile_context;
    bool ff = codegen_type_is_float(c, from), tf = codegen_type_is_float(c, to);

    if (ff && tf) {
        if (codegen_type_is_long_double(c, from) &&
            codegen_type_is_long_double(c, to))
            return v;
        if (codegen_type_is_long_double(c, to)) {
            if (v.kind == CODEGEN_VALUE_CONSTANT)
                return codegen_value_constant(
                    ld_of_d(f_val(fpk(e, from), v.integer)));
            return ld_call(e,
                           fpk(e, from) ? CODEGEN_LIBRARY_EXTENDDFTF2
                                        : CODEGEN_LIBRARY_EXTENDSFTF2,
                           &v, &from, 1, to);
        }
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return f_const(fpk(e, to), ld_to_d(v.integer));
        return ld_call(e,
                       fpk(e, to) ? CODEGEN_LIBRARY_TRUNCTFDF2
                                  : CODEGEN_LIBRARY_TRUNCTFSF2,
                       &v, &from, 1, to);
    }
    if (tf) {
        uint64_t fs = codegen_type_size(c, from);
        bool sg = !codegen_type_is_pointer(c, from) &&
                  codegen_type_is_signed(c, from);
        cc::ast_qualified_type at;
        int fn;

        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            i128 x = codegen_integer_truncate(c, v.integer, from);

            return codegen_value_constant(
                static_cast<i128>(common::softfloat_of_integer(x, sg)));
        }
        if (fs == 16) {
            fn = sg ? CODEGEN_LIBRARY_FLOATTITF : CODEGEN_LIBRARY_FLOATUNTITF,
            at = sg ? codegen_type_primitive(cc::AST_TYPE_INT128)
                    : codegen_type_primitive(cc::AST_TYPE_UINT128);
        } else if (fs == 8) {
            fn = sg ? CODEGEN_LIBRARY_FLOATDITF : CODEGEN_LIBRARY_FLOATUNDITF,
            at = sg ? codegen_type_primitive(cc::AST_TYPE_LONG)
                    : codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG);
        } else {
            toreg(e, &v);
            if (fs < 4)
                extend(e, v.register_number, v.register_number,
                       static_cast<int>(fs), sg);
            fn = sg ? CODEGEN_LIBRARY_FLOATSITF : CODEGEN_LIBRARY_FLOATUNSITF,
            at = sg ? codegen_type_primitive(cc::AST_TYPE_INT)
                    : codegen_type_primitive(cc::AST_TYPE_UNSIGNED_INT);
        }
        return ld_call(e, fn, &v, &at, 1, to);
    }
    {
        uint64_t ts = codegen_type_size(c, to);
        bool sg =
            !codegen_type_is_pointer(c, to) && codegen_type_is_signed(c, to);
        int fn;
        cc::ast_qualified_type rt;
        codegen_value r;

        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            double x = ld_to_d(v.integer);

            i128 selected;
            if (sg) {
                selected = static_cast<i128>(x);
            } else {
                selected = static_cast<i128>(static_cast<u128>(x));
            }
            return codegen_value_constant(
                codegen_integer_truncate(c, selected, to));
        }
        if (ts == 16) {
            int selected_2;
            if (sg) {
                selected_2 = CODEGEN_LIBRARY_FIXTFTI;
            } else {
                selected_2 = CODEGEN_LIBRARY_FIXUNSTFTI;
            }
            return ld_call(e, selected_2, &v, &from, 1, to);
        }
        if (ts == 8) {
            if (sg) {
                fn = CODEGEN_LIBRARY_FIXTFDI;
            } else {
                fn = CODEGEN_LIBRARY_FIXUNSTFDI;
            }
        } else if (sg) {
            fn = CODEGEN_LIBRARY_FIXTFSI;
        } else {
            fn = CODEGEN_LIBRARY_FIXUNSTFSI;
        }
        if (ts == 8) {
            if (sg) {
                rt = codegen_type_primitive(cc::AST_TYPE_LONG);
            } else {
                rt = codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG);
            }
        } else if (sg) {
            rt = codegen_type_primitive(cc::AST_TYPE_INT);
        } else {
            rt = codegen_type_primitive(cc::AST_TYPE_UNSIGNED_INT);
        }
        r = ld_call(e, fn, &v, &from, 1, rt);
        if (ts < 4) {
            toreg(e, &r);
            extend(e, r.register_number, r.register_number,
                   static_cast<int>(ts), sg);
        }
        return r;
    }
}

VPRIV codegen_value f_cast(codegen_context *e, codegen_value v,
                           cc::ast_qualified_type from,
                           cc::ast_qualified_type to)
{
    cc::Context *c = e->compile_context;
    bool ff = codegen_type_is_float(c, from), tf = codegen_type_is_float(c, to);

    if (v.kind == CODEGEN_VALUE_NONE)
        return v;
    if (KIND(c, from) == cc::AST_TYPE_BFLOAT16) {
        if (KIND(c, to) == cc::AST_TYPE_BFLOAT16)
            return v;
        v = call_named(e, CODEGEN_FIXED_REFERENCE(CODEGEN_LIBRARY_EXTENDBFSF2),
                       &v, &from, 1, codegen_type_primitive(cc::AST_TYPE_FLOAT),
                       false);
        return f_cast(e, v, codegen_type_primitive(cc::AST_TYPE_FLOAT), to);
    }
    if (KIND(c, to) == cc::AST_TYPE_BFLOAT16) {
        if (KIND(c, from) == cc::AST_TYPE_FLOAT16)
            v = f_cast(e, v, from, codegen_type_primitive(cc::AST_TYPE_FLOAT)),
            from = codegen_type_primitive(cc::AST_TYPE_FLOAT);
        if (!ff)
            v = f_cast(e, v, from, codegen_type_primitive(cc::AST_TYPE_DOUBLE)),
            from = codegen_type_primitive(cc::AST_TYPE_DOUBLE);
        return call_named(
            e,
            CODEGEN_FIXED_REFERENCE(codegen_type_is_long_double(c, from)
                                        ? CODEGEN_LIBRARY_TRUNCTFBF2
                                    : KIND(c, from) == cc::AST_TYPE_FLOAT
                                        ? CODEGEN_LIBRARY_TRUNCSFBF2
                                        : CODEGEN_LIBRARY_TRUNCDFBF2),
            &v, &from, 1, to, false);
    }
    if (KIND(c, from) == cc::AST_TYPE_FLOAT16 ||
        KIND(c, to) == cc::AST_TYPE_FLOAT16) {
        bool fh = KIND(c, from) == cc::AST_TYPE_FLOAT16;
        cc::ast_qualified_type wide;
        if (fh) {
            wide = to;
        } else {
            wide = from;
        }

        if (from == to)
            return v;
        if (fh && (!tf || codegen_type_is_long_double(c, to)))
            return f_cast(
                e,
                f_cast(e, v, from, codegen_type_primitive(cc::AST_TYPE_FLOAT)),
                codegen_type_primitive(cc::AST_TYPE_FLOAT), to);
        if (!fh && codegen_type_is_long_double(c, from))
            return call_named(
                e, CODEGEN_FIXED_REFERENCE(CODEGEN_LIBRARY_TRUNCTFHF2), &v,
                &from, 1, to, false);
        if (!fh && !ff)
            return f_cast(
                e,
                f_cast(e, v, from, codegen_type_primitive(cc::AST_TYPE_DOUBLE)),
                codegen_type_primitive(cc::AST_TYPE_DOUBLE), to);
        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            if (fh) {
                return f_const_t(
                    e, to, common::h_to_d(static_cast<uint16_t>(v.integer)));
            } else {
                return codegen_value_constant(
                    common::softfloat_to_half(common::softfloat_of_double(
                        f_val(fpk(e, from), v.integer))));
            }
        }
        {
            bool d = KIND(c, wide) == cc::AST_TYPE_DOUBLE;
            uint32_t op;
            if (fh) {
                if (d) {
                    op = 0x1ee2c000u;
                } else {
                    op = 0x1ee24000u;
                }
            } else if (d) {
                op = 0x1e63c000u;
            } else {
                op = 0x1e23c000u;
            }

            f_load(e, !fh && d, FV0, &v);
            a64_record_emit_word(e, op | FV0 << 5 | FV0);
            a64_record_emit_word(
                e, a64_word_fmov_from_vector(fh && d, v.register_number, FV0));
            return v;
        }
    }
    if (KIND(c, to) == cc::AST_TYPE_BOOL)
        return f_tobool(e, v, from);
    if (codegen_type_is_long_double(c, from) ||
        codegen_type_is_long_double(c, to))
        return ld_cast(e, v, from, to);
    if (ff && tf) {
        int fd = fpk(e, from), td = fpk(e, to);

        if (fd == td)
            return v;
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return f_const(td, f_val(fd, v.integer));
        f_load(e, fd, FV0, &v);
        a64_record_emit_word(e, (fd ? 0x1e624000u : 0x1e22c000u) | FV0 << 5 |
                                    FV0); /* fcvt s<-d / d<-s */
        a64_record_emit_word(
            e, a64_word_fmov_from_vector(td, v.register_number, FV0));
        return v;
    }
    if (tf) {
        /* integer -> floating */
        int td = fpk(e, to);
        uint64_t fs = codegen_type_size(c, from);
        bool sg = !codegen_type_is_pointer(c, from) &&
                  codegen_type_is_signed(c, from);

        if (fs == 16) {
            /* __floattidf & co. */
            codegen_value r;
            cc::ast_qualified_type ft;
            if (sg) {
                ft = codegen_type_primitive(cc::AST_TYPE_INT128);
            } else {
                ft = codegen_type_primitive(cc::AST_TYPE_UINT128);
            }

            if (v.kind == CODEGEN_VALUE_CONSTANT) {
                double selected;
                if (td) {
                    if (sg) {
                        selected = static_cast<double>(v.integer);
                    } else {
                        selected =
                            static_cast<double>(static_cast<u128>(v.integer));
                    }
                } else if (sg) {
                    selected =
                        static_cast<double>(static_cast<float>(v.integer));
                } else {
                    selected = static_cast<double>(
                        static_cast<float>(static_cast<u128>(v.integer)));
                }
                return f_const(td, selected);
            }
            r = call_named(e,
                           CODEGEN_FIXED_REFERENCE(
                               sg ? (td ? CODEGEN_LIBRARY_FLOATTIDF
                                        : CODEGEN_LIBRARY_FLOATTISF)
                                  : (td ? CODEGEN_LIBRARY_FLOATUNTIDF
                                        : CODEGEN_LIBRARY_FLOATUNTISF)),
                           &v, &ft, 1, to, false);
            return r;
        }
        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            i128 x = codegen_integer_truncate(c, v.integer, from);

            /* Round directly to float: going through double loses the
			 * sticky bit for integers just above a float midpoint. */
            double selected_2;
            if (td) {
                if (sg) {
                    selected_2 = static_cast<double>(static_cast<int64_t>(x));
                } else {
                    selected_2 = static_cast<double>(static_cast<uint64_t>(x));
                }
            } else if (sg) {
                selected_2 = static_cast<double>(
                    static_cast<float>(static_cast<int64_t>(x)));
            } else {
                selected_2 = static_cast<double>(
                    static_cast<float>(static_cast<uint64_t>(x)));
            }
            return f_const(td, selected_2);
        }
        toreg(e, &v);
        if (fs < 4)
            extend(e, v.register_number, v.register_number,
                   static_cast<int>(fs), sg);
        /* scvtf/ucvtf v16, x/w */
        a64_record_emit_word(
            e, (fs == 8 ? 0x9e220000u : 0x1e220000u) | (sg ? 0 : 0x10000u) |
                   static_cast<unsigned>(td) << 22 |
                   static_cast<unsigned>(v.register_number) << 5 | FV0);
        a64_record_emit_word(
            e, a64_word_fmov_from_vector(td, v.register_number, FV0));
        return v;
    }
    {
        /* floating -> integer (fcvtzs/fcvtzu, x or w) */
        int fd = fpk(e, from);
        uint64_t ts = codegen_type_size(c, to);
        bool sg =
            !codegen_type_is_pointer(c, to) && codegen_type_is_signed(c, to);

        if (ts == 16) {
            /* __fixdfti & co. */
            if (v.kind == CODEGEN_VALUE_CONSTANT) {
                double x = f_val(fd, v.integer);

                i128 selected_3;
                if (sg) {
                    selected_3 = static_cast<i128>(x);
                } else {
                    selected_3 = static_cast<i128>(static_cast<u128>(x));
                }
                return codegen_value_constant(selected_3);
            }
            return call_named(
                e,
                CODEGEN_FIXED_REFERENCE(sg ? (fd ? CODEGEN_LIBRARY_FIXDFTI
                                                 : CODEGEN_LIBRARY_FIXSFTI)
                                           : (fd ? CODEGEN_LIBRARY_FIXUNSDFTI
                                                 : CODEGEN_LIBRARY_FIXUNSSFTI)),
                &v, &from, 1, to, false);
        }
        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            double x = f_val(fd, v.integer);

            i128 selected_4;
            if (sg) {
                selected_4 = static_cast<i128>(static_cast<int64_t>(x));
            } else {
                selected_4 = static_cast<i128>(static_cast<uint64_t>(x));
            }
            return codegen_value_constant(
                codegen_integer_truncate(c, selected_4, to));
        }
        f_load(e, fd, FV0, &v);
        a64_record_emit_word(e, (ts == 8 ? 0x9e380000u : 0x1e380000u) |
                                    (sg ? 0 : 0x10000u) |
                                    static_cast<unsigned>(fd) << 22 | FV0 << 5 |
                                    static_cast<unsigned>(v.register_number));
        if (ts < 4)
            extend(e, v.register_number, v.register_number,
                   static_cast<int>(ts), sg);
        return v;
    }
}
