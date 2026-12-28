/* vcc front end: constant folding of builtins (cc_builtin_classify_type, cc_builtin_fold); see builtin-table.c for where a builtin's other facts live */
#include "cc-internal.h"
#include "frontend/builtin-fold.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <limits>

namespace cc
{

static int builtin_classify_type(cc::Context *c, cc::AstQualifiedType t)
{
    switch (cc::type_kind(c, t)) {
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
    case cc::CcBuiltinClz:
    case cc::CcBuiltinClzl:
    case cc::CcBuiltinClzll:
        return VfoldClz;
    case cc::CcBuiltinCtz:
    case cc::CcBuiltinCtzl:
    case cc::CcBuiltinCtzll:
        return VfoldCtz;
    case cc::CcBuiltinFfs:
    case cc::CcBuiltinFfsl:
    case cc::CcBuiltinFfsll:
        return VfoldFfs;
    case cc::CcBuiltinPopcount:
    case cc::CcBuiltinPopcountl:
    case cc::CcBuiltinPopcountll:
        return VfoldPopcount;
    case cc::CcBuiltinParity:
    case cc::CcBuiltinParityl:
    case cc::CcBuiltinParityll:
        return VfoldParity;
    case cc::CcBuiltinClrsb:
    case cc::CcBuiltinClrsbl:
    case cc::CcBuiltinClrsbll:
        return VfoldClrsb;
    case cc::CcBuiltinBswap16:
    case cc::CcBuiltinBswap32:
    case cc::CcBuiltinBswap64:
        return VfoldBswap;
    case cc::CcBuiltinBitreverse8:
    case cc::CcBuiltinBitreverse16:
    case cc::CcBuiltinBitreverse32:
    case cc::CcBuiltinBitreverse64:
        return VfoldBitreverse;
    case cc::CcBuiltinRotl8:
    case cc::CcBuiltinRotl16:
    case cc::CcBuiltinRotl32:
    case cc::CcBuiltinRotl64:
        return VfoldRotateLeft;
    case cc::CcBuiltinRotr8:
    case cc::CcBuiltinRotr16:
    case cc::CcBuiltinRotr32:
    case cc::CcBuiltinRotr64:
        return VfoldRotateRight;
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
    cc::Value a{};

    v->kind = cc::CcValueInteger;
    v->ice = true;
    switch (x->aux) {
    case cc::CcBuiltinObjectSize:
    case cc::CcBuiltinDynamicObjectSize: {
        cc::ObjectBound b{};
        if (!cc::constant_eval(c, arg[1], &a) || a.kind != cc::CcValueInteger)
            return false;
        if (cc::builtin_object_size_pointer_bound(c, arg[0], &b, 0,
                                                  static_cast<unsigned>(a.i))) {
            I128 selected = 0;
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
        return cc::constant_eval(c, arg[0], v) &&
               v->kind == cc::CcValueInteger && (v->i == 0 || v->i == 1);
    case cc::CcBuiltinExpect:
    case cc::CcBuiltinExpectProb:
        if (!cc::constant_eval(c, arg[0], v))
            return false;
        v->ice = v->ice && v->kind == cc::CcValueInteger;
        return true;
    case cc::CcBuiltinClassifyType:
        v->i = cc::builtin_classify_type(c, cc::node_at(c, arg[0])->ty);
        return true;
    case cc::CcBuiltinStrlen: {
        uint32_t s = arg[0];

        while (cc::node_at(c, s)->op == cc::AstNodeCast)
            s = cc::node_at(c, s)->a;
        if (cc::node_at(c, s)->op != cc::AstNodeString)
            return false;
        v->i = static_cast<I128>(strlen(c->strs[cc::node_at(c, s)->a].s));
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
        while (cc::node_at(c, n)->op == cc::AstNodeCast)
            n = cc::node_at(c, n)->a;
        if (cc::node_at(c, n)->op != cc::AstNodeString)
            return false;
        const char *text = c->strs[cc::node_at(c, n)->a].s;
        /* (the payload's bits: a long double that is a double has double's) */
        int p = 112;
        if (cc::type_kind(c, x->ty) == cc::AstTypeFloat16)
            p = 10;
        else if (cc::type_kind(c, x->ty) == cc::AstTypeFloat)
            p = 23;
        else if (cc::type_kind(c, x->ty) == cc::AstTypeDouble ||
                 c->o->target == pp::PpDarwin || c->o->microsoft_abi)
            p = 52;
        else if (cc::target_is_x86_64(c))
            p = 63;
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
        U128 q = 0;
        if (a.ld) {
            q = a.q;
        } else {
            q = common::softfloat_of_double(a.f);
        }
        unsigned exponent = static_cast<unsigned>(q >> 112) & 0x7fff;
        int kind = cc::type_kind(c, cc::node_at(c, arg[0])->ty);
        unsigned minimum = 0;
        if (kind == cc::AstTypeFloat16) {
            minimum = static_cast<unsigned int>(16383 - 14);
        } else if (kind == cc::AstTypeFloat || kind == cc::AstTypeBfloat16) {
            minimum = static_cast<unsigned int>(16383 - 126);
        } else if (kind == cc::AstTypeDouble || c->o->target == pp::PpDarwin ||
                   (c->o->microsoft_abi && kind != cc::AstTypeFloat128)) {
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
        cc::Value b{};
        if (x->c != 2 || cc::builtin_has_effects(c, arg[0], true) ||
            cc::builtin_has_effects(c, arg[1], true) ||
            !cc::constant_eval(c, arg[0], &a) ||
            !cc::constant_eval(c, arg[1], &b) ||
            (a.kind != cc::CcValueFloat && a.kind != cc::CcValueInteger) ||
            (b.kind != cc::CcValueFloat && b.kind != cc::CcValueInteger))
            return false;
        int p = 0;
        for (unsigned i = 0; i < 2; i++)
            if (cc::type_is_float(c, cc::node_at(c, arg[i])->ty)) {
                int kind = cc::type_kind(c, cc::node_at(c, arg[i])->ty);
                int bits = 0;
                if (kind == cc::AstTypeBfloat16) {
                    bits = 7;
                } else if (kind == cc::AstTypeFloat16) {
                    bits = 10;
                } else if (kind == cc::AstTypeFloat) {
                    bits = 23;
                } else if (kind == cc::AstTypeDouble ||
                           c->o->target == pp::PpDarwin ||
                           (c->o->microsoft_abi &&
                            kind != cc::AstTypeFloat128)) {
                    bits = 52;
                } else {
                    bits =
                        cc::float_precision_bits(c, cc::node_at(c, arg[i])->ty);
                }
                common::keep_max(p, bits);
            }
        if (!p)
            return false;
        U128 l = 0;
        if (a.kind == cc::CcValueFloat) {
            if (a.ld) {
                l = a.q;
            } else {
                l = common::softfloat_of_double(a.f);
            }
        } else {
            l = common::softfloat_of_integer_with_precision(
                a.i, cc::type_is_signed(c, cc::node_at(c, arg[0])->ty), p);
        }
        U128 r = 0;
        if (b.kind == cc::CcValueFloat) {
            if (b.ld) {
                r = b.q;
            } else {
                r = common::softfloat_of_double(b.f);
            }
        } else {
            r = common::softfloat_of_integer_with_precision(
                b.i, cc::type_is_signed(c, cc::node_at(c, arg[1])->ty), p);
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
    case cc::CcBuiltinClz:
    case cc::CcBuiltinClzl:
    case cc::CcBuiltinClzll:
    case cc::CcBuiltinCtz:
    case cc::CcBuiltinCtzl:
    case cc::CcBuiltinCtzll:
    case cc::CcBuiltinFfs:
    case cc::CcBuiltinFfsl:
    case cc::CcBuiltinFfsll:
    case cc::CcBuiltinPopcount:
    case cc::CcBuiltinPopcountl:
    case cc::CcBuiltinPopcountll:
    case cc::CcBuiltinParity:
    case cc::CcBuiltinParityl:
    case cc::CcBuiltinParityll:
    case cc::CcBuiltinBswap16:
    case cc::CcBuiltinBswap32:
    case cc::CcBuiltinBswap64:
    case cc::CcBuiltinBitreverse8:
    case cc::CcBuiltinBitreverse16:
    case cc::CcBuiltinBitreverse32:
    case cc::CcBuiltinBitreverse64:
    case cc::CcBuiltinRotl8:
    case cc::CcBuiltinRotl16:
    case cc::CcBuiltinRotl32:
    case cc::CcBuiltinRotl64:
    case cc::CcBuiltinRotr8:
    case cc::CcBuiltinRotr16:
    case cc::CcBuiltinRotr32:
    case cc::CcBuiltinRotr64:
    case cc::CcBuiltinClrsb:
    case cc::CcBuiltinClrsbl:
    case cc::CcBuiltinClrsbll: {
        cc::AstQualifiedType at = 0;
        unsigned bits = 0;
        U128 u = 0, r = 0;
        int operation = cc::builtin_integer_operation(x->aux);

        if (!cc::constant_eval(c, arg[0], &a) || a.kind != cc::CcValueInteger)
            return false;
        at = cc::node_at(c, arg[0])->ty;
        bits = static_cast<unsigned>(cc::type_size(c, at)) * 8;
        u = static_cast<U128>(
            cc::constant_truncate(c, a.i, cc::type_unsigned(c, at)));
        v->ice = a.ice;
        if (operation == VfoldRotateLeft || operation == VfoldRotateRight) {
            cc::Value count{};

            if (x->c != 2 || !cc::constant_eval(c, arg[1], &count) ||
                count.kind != cc::CcValueInteger)
                return false;
            r = vfold_rotate(u, bits, static_cast<U128>(count.i),
                             operation == VfoldRotateRight);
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
