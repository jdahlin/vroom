/* vcc front end: constant folding of builtins (cc_builtin_classify_type, cc_builtin_fold); see builtin-table.c for where a builtin's other facts live */
#include "cc-internal.h"
#include "frontend/builtin-fold.h"
#include <limits>

namespace cc
{

static int builtin_classify_type(cc::Context *c, cc::ast_qualified_type t)
{
    switch (AST_TYPE_KIND(c, t)) {
    case cc::AST_TYPE_VOID:
        return 0;
    case cc::AST_TYPE_BOOL:
        return 4;
    case cc::AST_TYPE_ENUM:
        return 3;
    case cc::AST_TYPE_POINTER:
        return 5;
    case cc::AST_TYPE_STRUCT:
        return 12;
    case cc::AST_TYPE_UNION:
        return 13;
    case cc::AST_TYPE_ARRAY:
        return 5;
    case cc::AST_TYPE_FUNCTION:
        return 5;
    default:
        if (cc::type_is_float(c, t))
            return 8;
        return 1;
    }
}

/* the operation of frontend/builtin-fold.h an integer builtin node is, or
   vfold_none */
static int builtin_integer_operation(unsigned id)
{
    switch (id) {
    case cc::CC_BUILTIN_CLZ:
    case cc::CC_BUILTIN_CLZL:
    case cc::CC_BUILTIN_CLZLL:
        return vfold_clz;
    case cc::CC_BUILTIN_CTZ:
    case cc::CC_BUILTIN_CTZL:
    case cc::CC_BUILTIN_CTZLL:
        return vfold_ctz;
    case cc::CC_BUILTIN_FFS:
    case cc::CC_BUILTIN_FFSL:
    case cc::CC_BUILTIN_FFSLL:
        return vfold_ffs;
    case cc::CC_BUILTIN_POPCOUNT:
    case cc::CC_BUILTIN_POPCOUNTL:
    case cc::CC_BUILTIN_POPCOUNTLL:
        return vfold_popcount;
    case cc::CC_BUILTIN_PARITY:
    case cc::CC_BUILTIN_PARITYL:
    case cc::CC_BUILTIN_PARITYLL:
        return vfold_parity;
    case cc::CC_BUILTIN_CLRSB:
    case cc::CC_BUILTIN_CLRSBL:
    case cc::CC_BUILTIN_CLRSBLL:
        return vfold_clrsb;
    case cc::CC_BUILTIN_BSWAP16:
    case cc::CC_BUILTIN_BSWAP32:
    case cc::CC_BUILTIN_BSWAP64:
        return vfold_bswap;
    case cc::CC_BUILTIN_BITREVERSE8:
    case cc::CC_BUILTIN_BITREVERSE16:
    case cc::CC_BUILTIN_BITREVERSE32:
    case cc::CC_BUILTIN_BITREVERSE64:
        return vfold_bitreverse;
    case cc::CC_BUILTIN_ROTL8:
    case cc::CC_BUILTIN_ROTL16:
    case cc::CC_BUILTIN_ROTL32:
    case cc::CC_BUILTIN_ROTL64:
        return vfold_rotate_left;
    case cc::CC_BUILTIN_ROTR8:
    case cc::CC_BUILTIN_ROTR16:
    case cc::CC_BUILTIN_ROTR32:
    case cc::CC_BUILTIN_ROTR64:
        return vfold_rotate_right;
    default:
        return vfold_none;
    }
}

/*
 * Whether a builtin node of this id changes nothing by itself: its value
 * depends on its arguments alone (what cc_builtin_fold computes), so the
 * effects of the node are those of its arguments.  An array bound of such a
 * call that folds is a constant bound, as in clang (which folds a bound
 * that is not an integer constant expression and says it is an extension).
 */
CC_PRIVATE bool builtin_is_pure(unsigned id)
{
    if (cc::builtin_integer_operation(id) != vfold_none)
        return true;
    switch (id) {
    case cc::CC_BUILTIN_CLASSIFY_TYPE:
    case cc::CC_BUILTIN_CONSTANT_P:
    case cc::CC_BUILTIN_EH_RETURN_DATA_REGNO:
    case cc::CC_BUILTIN_EXPECT:
    case cc::CC_BUILTIN_EXPECT_PROB:
    case cc::CC_BUILTIN_ISNAN:
    case cc::CC_BUILTIN_ISINF:
    case cc::CC_BUILTIN_ISINF_SIGN:
    case cc::CC_BUILTIN_ISFINITE:
    case cc::CC_BUILTIN_ISNORMAL:
    case cc::CC_BUILTIN_SIGNBIT:
    case cc::CC_BUILTIN_ISSIGNALING:
    case cc::CC_BUILTIN_ISGREATER:
    case cc::CC_BUILTIN_ISGREATEREQUAL:
    case cc::CC_BUILTIN_ISLESS:
    case cc::CC_BUILTIN_ISLESSEQUAL:
    case cc::CC_BUILTIN_ISLESSGREATER:
    case cc::CC_BUILTIN_ISUNORDERED:
    case cc::CC_BUILTIN_OBJECT_SIZE:
    case cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE:
        return true;
    default:
        return false;
    }
}

CC_PRIVATE bool builtin_fold(cc::Context *c, const cc::node *x, cc::Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    cc::Value a;

    v->kind = cc::CC_VALUE_INTEGER;
    v->ice = true;
    switch (x->aux) {
    case cc::CC_BUILTIN_OBJECT_SIZE:
    case cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE: {
        cc::ObjectBound b;
        if (!cc::constant_eval(c, arg[1], &a) || a.kind != cc::CC_VALUE_INTEGER)
            return false;
        if (cc::builtin_object_size_pointer_bound(c, arg[0], &b, 0,
                                                  static_cast<unsigned>(a.i))) {
            i128 selected;
            if ((a.i & 1) && (b.whole < 0 || b.sub < b.whole)) {
                selected = b.sub;
            } else {
                selected = b.whole;
            }
            const i128 end = selected;
            if (end < 0) {
                if (a.i & 2) {
                    v->i = 0;
                } else {
                    v->i = static_cast<i128>(static_cast<uint64_t>(-1));
                }
            } else if (b.offset < 0 || b.offset > end) {
                v->i = 0;
            } else {
                v->i = end - b.offset;
            }
        } else {
            if (a.i & 2) {
                v->i = 0;
            } else {
                v->i = static_cast<i128>(static_cast<uint64_t>(-1));
            }
        }
        v->ice = false;
        return true;
    }
    case cc::CC_BUILTIN_CONSTANT_P:
        if (cc::constant_eval(c, arg[0], &a) &&
            (a.kind == cc::CC_VALUE_INTEGER || a.kind == cc::CC_VALUE_FLOAT ||
             (a.kind == cc::CC_VALUE_ADDRESS && a.str && a.i == 0)))
            v->i = 1;
        else
            v->i = 0;
        return true;
    case cc::CC_BUILTIN_EH_RETURN_DATA_REGNO:
        /* the DWARF register number of exception data N: N, for the two
           data registers of x86-64 (rax, rdx) and arm64 (x0, x1) */
        if (!cc::constant_eval(c, arg[0], v) ||
            v->kind != cc::CC_VALUE_INTEGER || (v->i != 0 && v->i != 1))
            return false;
        return true;
    case cc::CC_BUILTIN_EXPECT:
    case cc::CC_BUILTIN_EXPECT_PROB:
        if (!cc::constant_eval(c, arg[0], v))
            return false;
        v->ice = v->ice && v->kind == cc::CC_VALUE_INTEGER;
        return true;
    case cc::CC_BUILTIN_CLASSIFY_TYPE:
        v->i = cc::builtin_classify_type(c, AST_NODE(arg[0])->ty);
        return true;
    case cc::CC_BUILTIN_STRLEN: {
        uint32_t s = arg[0];

        while (AST_NODE(s)->op == cc::AST_NODE_CAST)
            s = AST_NODE(s)->a;
        if (AST_NODE(s)->op != cc::AST_NODE_STRING)
            return false;
        v->i = static_cast<i128>(strlen(c->strs[AST_NODE(s)->a].s));
        v->ice =
            true; /* clang: an integer constant expression (the kernel's __is_constexpr
				   picks __builtin_strlen over __fortify_strlen in static initializers);
				   the library strlen("...") only folds (const.c) */
        return true;
    }
    case cc::CC_BUILTIN_HUGE_VAL:
    case cc::CC_BUILTIN_HUGE_VALF:
    case cc::CC_BUILTIN_INF:
    case cc::CC_BUILTIN_INFF:
        v->kind = cc::CC_VALUE_FLOAT,
        v->f = std::numeric_limits<double>::infinity(), v->ice = false;
        return true;
    case cc::CC_BUILTIN_NAN:
    case cc::CC_BUILTIN_NANF:
    case cc::CC_BUILTIN_NANS: {
        uint32_t n = arg[0];
        while (AST_NODE(n)->op == cc::AST_NODE_CAST)
            n = AST_NODE(n)->a;
        if (AST_NODE(n)->op != cc::AST_NODE_STRING)
            return false;
        const char *text = c->strs[AST_NODE(n)->a].s;
        int p = AST_TYPE_KIND(c, x->ty) == cc::AST_TYPE_FLOAT16  ? 10
                : AST_TYPE_KIND(c, x->ty) == cc::AST_TYPE_FLOAT  ? 23
                : AST_TYPE_KIND(c, x->ty) == cc::AST_TYPE_DOUBLE ? 52
                : c->o->target == pp::PP_DARWIN                  ? 52
                : CC_X86_64(c)                                   ? 63
                                                                 : 112;
        if (!common::softfloat_nan_payload(
                text, p, x->aux == cc::CC_BUILTIN_NANS, &v->q))
            return false;
        v->kind = cc::CC_VALUE_FLOAT, v->ld = true,
        v->f = common::softfloat_to_double(v->q), v->ice = false;
        return true;
    }
    case cc::CC_BUILTIN_ISNAN:
    case cc::CC_BUILTIN_ISINF:
    case cc::CC_BUILTIN_ISINF_SIGN:
    case cc::CC_BUILTIN_ISFINITE:
    case cc::CC_BUILTIN_ISNORMAL:
    case cc::CC_BUILTIN_SIGNBIT: {
        if (cc::builtin_has_effects(c, arg[0], true) ||
            !cc::constant_eval(c, arg[0], &a) || a.kind != cc::CC_VALUE_FLOAT)
            return false;
        u128 q;
        if (a.ld) {
            q = a.q;
        } else {
            q = common::softfloat_of_double(a.f);
        }
        unsigned exponent = static_cast<unsigned>(q >> 112) & 0x7fff;
        int kind = AST_TYPE_KIND(c, AST_NODE(arg[0])->ty);
        unsigned minimum;
        if (kind == cc::AST_TYPE_FLOAT16) {
            minimum = static_cast<unsigned int>(16383 - 14);
        } else if (kind == cc::AST_TYPE_FLOAT ||
                   kind == cc::AST_TYPE_BFLOAT16) {
            minimum = static_cast<unsigned int>(16383 - 126);
        } else if (kind == cc::AST_TYPE_DOUBLE ||
                   c->o->target == pp::PP_DARWIN) {
            minimum = static_cast<unsigned int>(16383 - 1022);
        } else {
            minimum = 1;
        }
        switch (x->aux) {
        case cc::CC_BUILTIN_ISNAN:
            v->i = common::softfloat_is_nan(q);
            break;
        case cc::CC_BUILTIN_ISINF:
            v->i = common::softfloat_is_infinity(q);
            break;
        case cc::CC_BUILTIN_ISINF_SIGN: {
            if (common::softfloat_is_infinity(q)) {
                if (q >> 127) {
                    v->i = -1;
                } else {
                    v->i = 1;
                }
            } else {
                v->i = 0;
            }
        } break;
        case cc::CC_BUILTIN_ISFINITE:
            v->i = exponent != 0x7fff;
            break;
        case cc::CC_BUILTIN_ISNORMAL:
            v->i = exponent >= minimum && exponent != 0x7fff;
            break;
        default:
            v->i = q >> 127;
            break;
        }
        v->ice = false;
        return true;
    }
    case cc::CC_BUILTIN_ISGREATER:
    case cc::CC_BUILTIN_ISGREATEREQUAL:
    case cc::CC_BUILTIN_ISLESS:
    case cc::CC_BUILTIN_ISLESSEQUAL:
    case cc::CC_BUILTIN_ISLESSGREATER:
    case cc::CC_BUILTIN_ISUNORDERED: {
        cc::Value b;
        if (x->c != 2 || cc::builtin_has_effects(c, arg[0], true) ||
            cc::builtin_has_effects(c, arg[1], true) ||
            !cc::constant_eval(c, arg[0], &a) ||
            !cc::constant_eval(c, arg[1], &b) ||
            (a.kind != cc::CC_VALUE_FLOAT && a.kind != cc::CC_VALUE_INTEGER) ||
            (b.kind != cc::CC_VALUE_FLOAT && b.kind != cc::CC_VALUE_INTEGER))
            return false;
        int p = 0;
        for (unsigned i = 0; i < 2; i++)
            if (cc::type_is_float(c, AST_NODE(arg[i])->ty)) {
                int kind = AST_TYPE_KIND(c, AST_NODE(arg[i])->ty);
                int bits;
                if (kind == cc::AST_TYPE_BFLOAT16) {
                    bits = 7;
                } else if (kind == cc::AST_TYPE_FLOAT16) {
                    bits = 10;
                } else if (kind == cc::AST_TYPE_FLOAT) {
                    bits = 23;
                } else if (kind == cc::AST_TYPE_DOUBLE ||
                           c->o->target == pp::PP_DARWIN) {
                    bits = 52;
                } else {
                    bits = cc::float_precision_bits(c, AST_NODE(arg[i])->ty);
                }
                if (bits > p)
                    p = bits;
            }
        if (!p)
            return false;
        u128 l;
        if (a.kind == cc::CC_VALUE_FLOAT) {
            if (a.ld) {
                l = a.q;
            } else {
                l = common::softfloat_of_double(a.f);
            }
        } else {
            l = common::softfloat_of_integer_with_precision(
                a.i, cc::type_is_signed(c, AST_NODE(arg[0])->ty), p);
        }
        u128 r;
        if (b.kind == cc::CC_VALUE_FLOAT) {
            if (b.ld) {
                r = b.q;
            } else {
                r = common::softfloat_of_double(b.f);
            }
        } else {
            r = common::softfloat_of_integer_with_precision(
                b.i, cc::type_is_signed(c, AST_NODE(arg[1])->ty), p);
        }
        int order = common::softfloat_compare(l, r);
        switch (x->aux) {
        case cc::CC_BUILTIN_ISGREATER:
            v->i = order == 1;
            break;
        case cc::CC_BUILTIN_ISGREATEREQUAL:
            v->i = order == 1 || order == 0;
            break;
        case cc::CC_BUILTIN_ISLESS:
            v->i = order == -1;
            break;
        case cc::CC_BUILTIN_ISLESSEQUAL:
            v->i = order == -1 || order == 0;
            break;
        case cc::CC_BUILTIN_ISLESSGREATER:
            v->i = order == -1 || order == 1;
            break;
        default:
            v->i = order == 2;
            break;
        }
        v->ice = false;
        return true;
    }
    case cc::CC_BUILTIN_ISSIGNALING:
        if (!cc::constant_eval(c, arg[0], &a) || a.kind != cc::CC_VALUE_FLOAT)
            return false;
        if (a.ld) {
            v->i = static_cast<i128>(common::softfloat_is_nan(a.q) &&
                                     !(a.q & (static_cast<u128>(1) << 111)));
        } else {
            v->i = 0;
        }
        v->ice = false;
        return true;
    case cc::CC_BUILTIN_CLZ:
    case cc::CC_BUILTIN_CLZL:
    case cc::CC_BUILTIN_CLZLL:
    case cc::CC_BUILTIN_CTZ:
    case cc::CC_BUILTIN_CTZL:
    case cc::CC_BUILTIN_CTZLL:
    case cc::CC_BUILTIN_FFS:
    case cc::CC_BUILTIN_FFSL:
    case cc::CC_BUILTIN_FFSLL:
    case cc::CC_BUILTIN_POPCOUNT:
    case cc::CC_BUILTIN_POPCOUNTL:
    case cc::CC_BUILTIN_POPCOUNTLL:
    case cc::CC_BUILTIN_PARITY:
    case cc::CC_BUILTIN_PARITYL:
    case cc::CC_BUILTIN_PARITYLL:
    case cc::CC_BUILTIN_BSWAP16:
    case cc::CC_BUILTIN_BSWAP32:
    case cc::CC_BUILTIN_BSWAP64:
    case cc::CC_BUILTIN_BITREVERSE8:
    case cc::CC_BUILTIN_BITREVERSE16:
    case cc::CC_BUILTIN_BITREVERSE32:
    case cc::CC_BUILTIN_BITREVERSE64:
    case cc::CC_BUILTIN_ROTL8:
    case cc::CC_BUILTIN_ROTL16:
    case cc::CC_BUILTIN_ROTL32:
    case cc::CC_BUILTIN_ROTL64:
    case cc::CC_BUILTIN_ROTR8:
    case cc::CC_BUILTIN_ROTR16:
    case cc::CC_BUILTIN_ROTR32:
    case cc::CC_BUILTIN_ROTR64:
    case cc::CC_BUILTIN_CLRSB:
    case cc::CC_BUILTIN_CLRSBL:
    case cc::CC_BUILTIN_CLRSBLL: {
        cc::ast_qualified_type at;
        unsigned bits;
        u128 u, r = 0;
        int operation = cc::builtin_integer_operation(x->aux);

        if (!cc::constant_eval(c, arg[0], &a) || a.kind != cc::CC_VALUE_INTEGER)
            return false;
        at = AST_NODE(arg[0])->ty;
        bits = static_cast<unsigned>(cc::type_size(c, at)) * 8;
        u = static_cast<u128>(
            cc::constant_truncate(c, a.i, cc::type_unsigned(c, at)));
        v->ice = a.ice;
        if (operation == vfold_rotate_left || operation == vfold_rotate_right) {
            cc::Value count;

            if (x->c != 2 || !cc::constant_eval(c, arg[1], &count) ||
                count.kind != cc::CC_VALUE_INTEGER)
                return false;
            r = vfold_rotate(u, bits, static_cast<u128>(count.i),
                             operation == vfold_rotate_right);
            v->ice = v->ice && count.ice;
        } else if (!vfold_integer(operation, u, bits, &r)) {
            return false; /* clz and ctz of 0 are undefined */
        }
        v->i = cc::constant_truncate(c, static_cast<i128>(r), x->ty);
        return true;
    }
    default:
        return false;
    }
}

} // namespace cc
