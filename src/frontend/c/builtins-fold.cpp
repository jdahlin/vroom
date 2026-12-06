/* vcc front end: constant folding of builtins (cc_builtin_classify_type, cc_builtin_fold); see builtin-table.c for where a builtin's other facts live */
#include "cc-internal.h"
#include "frontend/builtin-fold.h"
#include <limits>

namespace cc
{

static int builtin_classify_type(cc::Context *c, cc::AstQualifiedType t)
{
    switch (AST_TYPE_KIND(c, t)) {
    case cc::AstTypeVoid:
        return 0;
    case cc::AstTypeBool:
        return 4;
    case cc::AstTypeEnum:
        return 3;
    case cc::AstTypePointer:
        return 5;
    case cc::AstTypeStruct:
        return 12;
    case cc::AstTypeUnion:
        return 13;
    case cc::AstTypeArray:
        return 5;
    case cc::AstTypeFunction:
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
    case cc::CcBuiltinFfs:
    case cc::CcBuiltinFfsl:
    case cc::CcBuiltinFfsll:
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
        return VfoldNone;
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
    if (cc::builtin_integer_operation(id) != VfoldNone)
        return true;
    switch (id) {
    case cc::CcBuiltinClassifyType:
    case cc::CcBuiltinConstantP:
    case cc::CcBuiltinEhReturnDataRegno:
    case cc::CcBuiltinExpect:
    case cc::CcBuiltinExpectProb:
    case cc::CcBuiltinIsnan:
    case cc::CcBuiltinIsinf:
    case cc::CcBuiltinIsinfSign:
    case cc::CcBuiltinIsfinite:
    case cc::CcBuiltinIsnormal:
    case cc::CcBuiltinSignbit:
    case cc::CcBuiltinIssignaling:
    case cc::CcBuiltinIsgreater:
    case cc::CcBuiltinIsgreaterequal:
    case cc::CcBuiltinIsless:
    case cc::CcBuiltinIslessequal:
    case cc::CcBuiltinIslessgreater:
    case cc::CcBuiltinIsunordered:
    case cc::CcBuiltinObjectSize:
    case cc::CcBuiltinDynamicObjectSize:
        return true;
    default:
        return false;
    }
}

CC_PRIVATE bool builtin_fold(cc::Context *c, const cc::Node *x, cc::Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    cc::Value a;

    v->kind = cc::CcValueInteger;
    v->ice = true;
    switch (x->aux) {
    case cc::CcBuiltinObjectSize:
    case cc::CcBuiltinDynamicObjectSize: {
        cc::ObjectBound b;
        if (!cc::constant_eval(c, arg[1], &a) || a.kind != cc::CcValueInteger)
            return false;
        if (cc::builtin_object_size_pointer_bound(c, arg[0], &b, 0,
                                                  static_cast<unsigned>(a.i))) {
            I128 selected;
            if ((a.i & 1) && (b.whole < 0 || b.sub < b.whole)) {
                selected = b.sub;
            } else {
                selected = b.whole;
            }
            const I128 end = selected;
            if (end < 0) {
                if (a.i & 2) {
                    v->i = 0;
                } else {
                    v->i = static_cast<I128>(static_cast<uint64_t>(-1));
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
                v->i = static_cast<I128>(static_cast<uint64_t>(-1));
            }
        }
        v->ice = false;
        return true;
    }
    case cc::CcBuiltinConstantP:
        if (cc::constant_eval(c, arg[0], &a) &&
            (a.kind == cc::CcValueInteger || a.kind == cc::CcValueFloat ||
             (a.kind == cc::CcValueAddress && a.str && a.i == 0)))
            v->i = 1;
        else
            v->i = 0;
        return true;
    case cc::CcBuiltinEhReturnDataRegno:
        /* the DWARF register number of exception data N: N, for the two
           data registers of x86-64 (rax, rdx) and arm64 (x0, x1) */
        if (!cc::constant_eval(c, arg[0], v) || v->kind != cc::CcValueInteger ||
            (v->i != 0 && v->i != 1))
            return false;
        return true;
    case cc::CcBuiltinExpect:
    case cc::CcBuiltinExpectProb:
        if (!cc::constant_eval(c, arg[0], v))
            return false;
        v->ice = v->ice && v->kind == cc::CcValueInteger;
        return true;
    case cc::CcBuiltinClassifyType:
        v->i = cc::builtin_classify_type(c, AST_NODE(arg[0])->ty);
        return true;
    case cc::CcBuiltinStrlen: {
        uint32_t s = arg[0];

        while (AST_NODE(s)->op == cc::AstNodeCast)
            s = AST_NODE(s)->a;
        if (AST_NODE(s)->op != cc::AstNodeString)
            return false;
        v->i = static_cast<I128>(strlen(c->strs[AST_NODE(s)->a].s));
        v->ice =
            true; /* clang: an integer constant expression (the kernel's __is_constexpr
				   picks __builtin_strlen over __fortify_strlen in static initializers);
				   the library strlen("...") only folds (const.c) */
        return true;
    }
    case cc::CcBuiltinHugeVal:
    case cc::CcBuiltinHugeValf:
    case cc::CcBuiltinInf:
    case cc::CcBuiltinInff:
        v->kind = cc::CcValueFloat,
        v->f = std::numeric_limits<double>::infinity(), v->ice = false;
        return true;
    case cc::CcBuiltinNan:
    case cc::CcBuiltinNanf:
    case cc::CcBuiltinNans: {
        uint32_t n = arg[0];
        while (AST_NODE(n)->op == cc::AstNodeCast)
            n = AST_NODE(n)->a;
        if (AST_NODE(n)->op != cc::AstNodeString)
            return false;
        const char *text = c->strs[AST_NODE(n)->a].s;
        int p = AST_TYPE_KIND(c, x->ty) == cc::AstTypeFloat16  ? 10
                : AST_TYPE_KIND(c, x->ty) == cc::AstTypeFloat  ? 23
                : AST_TYPE_KIND(c, x->ty) == cc::AstTypeDouble ? 52
                : c->o->target == pp::PpDarwin                 ? 52
                : CC_X86_64(c)                                 ? 63
                                                               : 112;
        if (!common::softfloat_nan_payload(text, p, x->aux == cc::CcBuiltinNans,
                                           &v->q))
            return false;
        v->kind = cc::CcValueFloat, v->ld = true,
        v->f = common::softfloat_to_double(v->q), v->ice = false;
        return true;
    }
    case cc::CcBuiltinIsnan:
    case cc::CcBuiltinIsinf:
    case cc::CcBuiltinIsinfSign:
    case cc::CcBuiltinIsfinite:
    case cc::CcBuiltinIsnormal:
    case cc::CcBuiltinSignbit: {
        if (cc::builtin_has_effects(c, arg[0], true) ||
            !cc::constant_eval(c, arg[0], &a) || a.kind != cc::CcValueFloat)
            return false;
        U128 q;
        if (a.ld) {
            q = a.q;
        } else {
            q = common::softfloat_of_double(a.f);
        }
        unsigned exponent = static_cast<unsigned>(q >> 112) & 0x7fff;
        int kind = AST_TYPE_KIND(c, AST_NODE(arg[0])->ty);
        unsigned minimum;
        if (kind == cc::AstTypeFloat16) {
            minimum = static_cast<unsigned int>(16383 - 14);
        } else if (kind == cc::AstTypeFloat || kind == cc::AstTypeBfloat16) {
            minimum = static_cast<unsigned int>(16383 - 126);
        } else if (kind == cc::AstTypeDouble || c->o->target == pp::PpDarwin) {
            minimum = static_cast<unsigned int>(16383 - 1022);
        } else {
            minimum = 1;
        }
        switch (x->aux) {
        case cc::CcBuiltinIsnan:
            v->i = common::softfloat_is_nan(q);
            break;
        case cc::CcBuiltinIsinf:
            v->i = common::softfloat_is_infinity(q);
            break;
        case cc::CcBuiltinIsinfSign: {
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
        case cc::CcBuiltinIsfinite:
            v->i = exponent != 0x7fff;
            break;
        case cc::CcBuiltinIsnormal:
            v->i = exponent >= minimum && exponent != 0x7fff;
            break;
        default:
            v->i = q >> 127;
            break;
        }
        v->ice = false;
        return true;
    }
    case cc::CcBuiltinIsgreater:
    case cc::CcBuiltinIsgreaterequal:
    case cc::CcBuiltinIsless:
    case cc::CcBuiltinIslessequal:
    case cc::CcBuiltinIslessgreater:
    case cc::CcBuiltinIsunordered: {
        cc::Value b;
        if (x->c != 2 || cc::builtin_has_effects(c, arg[0], true) ||
            cc::builtin_has_effects(c, arg[1], true) ||
            !cc::constant_eval(c, arg[0], &a) ||
            !cc::constant_eval(c, arg[1], &b) ||
            (a.kind != cc::CcValueFloat && a.kind != cc::CcValueInteger) ||
            (b.kind != cc::CcValueFloat && b.kind != cc::CcValueInteger))
            return false;
        int p = 0;
        for (unsigned i = 0; i < 2; i++)
            if (cc::type_is_float(c, AST_NODE(arg[i])->ty)) {
                int kind = AST_TYPE_KIND(c, AST_NODE(arg[i])->ty);
                int bits;
                if (kind == cc::AstTypeBfloat16) {
                    bits = 7;
                } else if (kind == cc::AstTypeFloat16) {
                    bits = 10;
                } else if (kind == cc::AstTypeFloat) {
                    bits = 23;
                } else if (kind == cc::AstTypeDouble ||
                           c->o->target == pp::PpDarwin) {
                    bits = 52;
                } else {
                    bits = cc::float_precision_bits(c, AST_NODE(arg[i])->ty);
                }
                if (bits > p)
                    p = bits;
            }
        if (!p)
            return false;
        U128 l;
        if (a.kind == cc::CcValueFloat) {
            if (a.ld) {
                l = a.q;
            } else {
                l = common::softfloat_of_double(a.f);
            }
        } else {
            l = common::softfloat_of_integer_with_precision(
                a.i, cc::type_is_signed(c, AST_NODE(arg[0])->ty), p);
        }
        U128 r;
        if (b.kind == cc::CcValueFloat) {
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
        case cc::CcBuiltinIsgreater:
            v->i = order == 1;
            break;
        case cc::CcBuiltinIsgreaterequal:
            v->i = order == 1 || order == 0;
            break;
        case cc::CcBuiltinIsless:
            v->i = order == -1;
            break;
        case cc::CcBuiltinIslessequal:
            v->i = order == -1 || order == 0;
            break;
        case cc::CcBuiltinIslessgreater:
            v->i = order == -1 || order == 1;
            break;
        default:
            v->i = order == 2;
            break;
        }
        v->ice = false;
        return true;
    }
    case cc::CcBuiltinIssignaling:
        if (!cc::constant_eval(c, arg[0], &a) || a.kind != cc::CcValueFloat)
            return false;
        if (a.ld) {
            v->i = static_cast<I128>(common::softfloat_is_nan(a.q) &&
                                     !(a.q & (static_cast<U128>(1) << 111)));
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
    case cc::CcBuiltinFfs:
    case cc::CcBuiltinFfsl:
    case cc::CcBuiltinFfsll:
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
        cc::AstQualifiedType at;
        unsigned bits;
        U128 u, r = 0;
        int operation = cc::builtin_integer_operation(x->aux);

        if (!cc::constant_eval(c, arg[0], &a) || a.kind != cc::CcValueInteger)
            return false;
        at = AST_NODE(arg[0])->ty;
        bits = static_cast<unsigned>(cc::type_size(c, at)) * 8;
        u = static_cast<U128>(
            cc::constant_truncate(c, a.i, cc::type_unsigned(c, at)));
        v->ice = a.ice;
        if (operation == vfold_rotate_left || operation == vfold_rotate_right) {
            cc::Value count;

            if (x->c != 2 || !cc::constant_eval(c, arg[1], &count) ||
                count.kind != cc::CcValueInteger)
                return false;
            r = vfold_rotate(u, bits, static_cast<U128>(count.i),
                             operation == vfold_rotate_right);
            v->ice = v->ice && count.ice;
        } else if (!vfold_integer(operation, u, bits, &r)) {
            return false; /* clz and ctz of 0 are undefined */
        }
        v->i = cc::constant_truncate(c, static_cast<I128>(r), x->ty);
        return true;
    }
    default:
        return false;
    }
}

} // namespace cc
