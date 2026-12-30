/* vcc front end: constant folding of builtins (cc_builtin_classify_type, cc_builtin_fold); see builtin-table.c for where a builtin's other facts live */
module;

#include <limits>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

static int builtin_classify_type(Context *c, AstQualifiedType t)
{
    switch (type_kind(c, t)) {
    case AstTypeKind::Void:
        return 0;
    case AstTypeKind::Bool:
        return 4;
    case AstTypeKind::Enum:
        return 3;
    case AstTypeKind::Pointer:
        return 5;
    case AstTypeKind::Struct:
        return 12;
    case AstTypeKind::Union:
        return 13;
    case AstTypeKind::Array:
        return 5;
    case AstTypeKind::Function:
        return 5;
    default:
        if (type_is_float(c, t))
            return 8;
        return 1;
    }
}

/* the operation of frontend/builtin-fold.h an integer builtin node is, or
   vfold_none */
static int builtin_integer_operation(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Clz:
    case BuiltinId::Clzl:
    case BuiltinId::Clzll:
        return VfoldClz;
    case BuiltinId::Ctz:
    case BuiltinId::Ctzl:
    case BuiltinId::Ctzll:
        return VfoldCtz;
    case BuiltinId::Ffs:
    case BuiltinId::Ffsl:
    case BuiltinId::Ffsll:
        return VfoldFfs;
    case BuiltinId::Popcount:
    case BuiltinId::Popcountl:
    case BuiltinId::Popcountll:
        return VfoldPopcount;
    case BuiltinId::Parity:
    case BuiltinId::Parityl:
    case BuiltinId::Parityll:
        return VfoldParity;
    case BuiltinId::Clrsb:
    case BuiltinId::Clrsbl:
    case BuiltinId::Clrsbll:
        return VfoldClrsb;
    case BuiltinId::Bswap16:
    case BuiltinId::Bswap32:
    case BuiltinId::Bswap64:
        return VfoldBswap;
    case BuiltinId::Bitreverse8:
    case BuiltinId::Bitreverse16:
    case BuiltinId::Bitreverse32:
    case BuiltinId::Bitreverse64:
        return VfoldBitreverse;
    case BuiltinId::Rotl8:
    case BuiltinId::Rotl16:
    case BuiltinId::Rotl32:
    case BuiltinId::Rotl64:
        return VfoldRotateLeft;
    case BuiltinId::Rotr8:
    case BuiltinId::Rotr16:
    case BuiltinId::Rotr32:
    case BuiltinId::Rotr64:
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
bool builtin_is_pure(BuiltinId id)
{
    if (builtin_integer_operation(id) != VfoldNone)
        return true;
    switch (id) {
    case BuiltinId::ClassifyType:
    case BuiltinId::ConstantP:
    case BuiltinId::EhReturnDataRegno:
    case BuiltinId::Expect:
    case BuiltinId::ExpectProb:
    case BuiltinId::Isnan:
    case BuiltinId::Isinf:
    case BuiltinId::IsinfSign:
    case BuiltinId::Isfinite:
    case BuiltinId::Isnormal:
    case BuiltinId::Signbit:
    case BuiltinId::Issignaling:
    case BuiltinId::Isgreater:
    case BuiltinId::Isgreaterequal:
    case BuiltinId::Isless:
    case BuiltinId::Islessequal:
    case BuiltinId::Islessgreater:
    case BuiltinId::Isunordered:
    case BuiltinId::ObjectSize:
    case BuiltinId::DynamicObjectSize:
        return true;
    default:
        return false;
    }
}

bool builtin_fold(Context *c, const Node *x, Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    Value a{};

    v->kind = ValueKind::Integer;
    v->ice = true;
    switch (x->builtin_id()) {
    case BuiltinId::ObjectSize:
    case BuiltinId::DynamicObjectSize: {
        ObjectBound b{};
        if (!constant_eval(c, arg[1], &a) || a.kind != ValueKind::Integer)
            return false;
        if (builtin_object_size_pointer_bound(c, arg[0], &b, 0,
                                              static_cast<unsigned>(a.i))) {
            const I128 end =
                (a.i & 1) && (b.whole < 0 || b.sub < b.whole) ? b.sub : b.whole;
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
    case BuiltinId::ConstantP:
        if (constant_eval(c, arg[0], &a) &&
            (a.kind == ValueKind::Integer || a.kind == ValueKind::Float ||
             (a.kind == ValueKind::Address && a.str && a.i == 0)))
            v->i = 1;
        else
            v->i = 0;
        return true;
    case BuiltinId::EhReturnDataRegno:
        /* the DWARF register number of exception data N: N, for the two
           data registers of x86-64 (rax, rdx) and arm64 (x0, x1) */
        return constant_eval(c, arg[0], v) && v->kind == ValueKind::Integer &&
               (v->i == 0 || v->i == 1);
    case BuiltinId::Expect:
    case BuiltinId::ExpectProb:
        if (!constant_eval(c, arg[0], v))
            return false;
        v->ice = v->ice && v->kind == ValueKind::Integer;
        return true;
    case BuiltinId::ClassifyType:
        v->i = builtin_classify_type(c, node_at(c, arg[0])->ty);
        return true;
    case BuiltinId::Strlen: {
        uint32_t s = arg[0];

        while (node_at(c, s)->op == AstNodeKind::Cast)
            s = node_at(c, s)->a;
        if (node_at(c, s)->op != AstNodeKind::String)
            return false;
        v->i = static_cast<I128>(strlen(c->strs[node_at(c, s)->a].s));
        v->ice =
            true; /* clang: an integer constant expression (the kernel's __is_constexpr
				   picks __builtin_strlen over __fortify_strlen in static initializers);
				   the library strlen("...") only folds (const.c) */
        return true;
    }
    case BuiltinId::HugeVal:
    case BuiltinId::HugeValf:
    case BuiltinId::Inf:
    case BuiltinId::Inff:
        v->kind = ValueKind::Float,
        v->f = std::numeric_limits<double>::infinity(), v->ice = false;
        return true;
    case BuiltinId::Nan:
    case BuiltinId::Nanf:
    case BuiltinId::Nans: {
        uint32_t n = arg[0];
        while (node_at(c, n)->op == AstNodeKind::Cast)
            n = node_at(c, n)->a;
        if (node_at(c, n)->op != AstNodeKind::String)
            return false;
        const char *text = c->strs[node_at(c, n)->a].s;
        /* (the payload's bits: a long double that is a double has double's) */
        int p = 112;
        if (type_kind(c, x->ty) == AstTypeKind::Float16)
            p = 10;
        else if (type_kind(c, x->ty) == AstTypeKind::Float)
            p = 23;
        else if (type_kind(c, x->ty) == AstTypeKind::Double ||
                 c->o->target == pp::PpDarwin || c->o->microsoft_abi)
            p = 52;
        else if (target_is_x86_64(c))
            p = 63;
        if (!common::softfloat_nan_payload(
                text, p, x->builtin_id() == BuiltinId::Nans, &v->q))
            return false;
        v->kind = ValueKind::Float, v->ld = true,
        v->f = common::softfloat_to_double(v->q), v->ice = false;
        return true;
    }
    case BuiltinId::Isnan:
    case BuiltinId::Isinf:
    case BuiltinId::IsinfSign:
    case BuiltinId::Isfinite:
    case BuiltinId::Isnormal:
    case BuiltinId::Signbit: {
        if (builtin_has_effects(c, arg[0], true) ||
            !constant_eval(c, arg[0], &a) || a.kind != ValueKind::Float)
            return false;
        U128 q = a.ld ? a.q : common::softfloat_of_double(a.f);
        unsigned exponent = static_cast<unsigned>(q >> 112) & 0x7fff;
        AstTypeKind kind = type_kind(c, node_at(c, arg[0])->ty);
        unsigned minimum = 0;
        if (kind == AstTypeKind::Float16) {
            minimum = static_cast<unsigned int>(16383 - 14);
        } else if (kind == AstTypeKind::Float ||
                   kind == AstTypeKind::Bfloat16) {
            minimum = static_cast<unsigned int>(16383 - 126);
        } else if (kind == AstTypeKind::Double ||
                   c->o->target == pp::PpDarwin ||
                   (c->o->microsoft_abi && kind != AstTypeKind::Float128)) {
            minimum = static_cast<unsigned int>(16383 - 1022);
        } else {
            minimum = 1;
        }
        switch (x->builtin_id()) {
        case BuiltinId::Isnan:
            v->i = common::softfloat_is_nan(q);
            break;
        case BuiltinId::Isinf:
            v->i = common::softfloat_is_infinity(q);
            break;
        case BuiltinId::IsinfSign: {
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
        case BuiltinId::Isfinite:
            v->i = exponent != 0x7fff;
            break;
        case BuiltinId::Isnormal:
            v->i = exponent >= minimum && exponent != 0x7fff;
            break;
        default:
            v->i = q >> 127;
            break;
        }
        v->ice = false;
        return true;
    }
    case BuiltinId::Isgreater:
    case BuiltinId::Isgreaterequal:
    case BuiltinId::Isless:
    case BuiltinId::Islessequal:
    case BuiltinId::Islessgreater:
    case BuiltinId::Isunordered: {
        Value b{};
        if (x->c != 2 || builtin_has_effects(c, arg[0], true) ||
            builtin_has_effects(c, arg[1], true) ||
            !constant_eval(c, arg[0], &a) || !constant_eval(c, arg[1], &b) ||
            (a.kind != ValueKind::Float && a.kind != ValueKind::Integer) ||
            (b.kind != ValueKind::Float && b.kind != ValueKind::Integer))
            return false;
        int p = 0;
        for (unsigned i = 0; i < 2; i++)
            if (type_is_float(c, node_at(c, arg[i])->ty)) {
                AstTypeKind kind = type_kind(c, node_at(c, arg[i])->ty);
                int bits = 0;
                if (kind == AstTypeKind::Bfloat16) {
                    bits = 7;
                } else if (kind == AstTypeKind::Float16) {
                    bits = 10;
                } else if (kind == AstTypeKind::Float) {
                    bits = 23;
                } else if (kind == AstTypeKind::Double ||
                           c->o->target == pp::PpDarwin ||
                           (c->o->microsoft_abi &&
                            kind != AstTypeKind::Float128)) {
                    bits = 52;
                } else {
                    bits = float_precision_bits(c, node_at(c, arg[i])->ty);
                }
                common::keep_max(p, bits);
            }
        if (!p)
            return false;
        U128 l = 0;
        if (a.kind == ValueKind::Float) {
            if (a.ld) {
                l = a.q;
            } else {
                l = common::softfloat_of_double(a.f);
            }
        } else {
            l = common::softfloat_of_integer_with_precision(
                a.i, type_is_signed(c, node_at(c, arg[0])->ty), p);
        }
        U128 r = 0;
        if (b.kind == ValueKind::Float) {
            if (b.ld) {
                r = b.q;
            } else {
                r = common::softfloat_of_double(b.f);
            }
        } else {
            r = common::softfloat_of_integer_with_precision(
                b.i, type_is_signed(c, node_at(c, arg[1])->ty), p);
        }
        int order = common::softfloat_compare(l, r);
        switch (x->builtin_id()) {
        case BuiltinId::Isgreater:
            v->i = order == 1;
            break;
        case BuiltinId::Isgreaterequal:
            v->i = order == 1 || order == 0;
            break;
        case BuiltinId::Isless:
            v->i = order == -1;
            break;
        case BuiltinId::Islessequal:
            v->i = order == -1 || order == 0;
            break;
        case BuiltinId::Islessgreater:
            v->i = order == -1 || order == 1;
            break;
        default:
            v->i = order == 2;
            break;
        }
        v->ice = false;
        return true;
    }
    case BuiltinId::Issignaling:
        if (!constant_eval(c, arg[0], &a) || a.kind != ValueKind::Float)
            return false;
        if (a.ld) {
            v->i = static_cast<I128>(common::softfloat_is_nan(a.q) &&
                                     !(a.q & (static_cast<U128>(1) << 111)));
        } else {
            v->i = 0;
        }
        v->ice = false;
        return true;
    case BuiltinId::Clz:
    case BuiltinId::Clzl:
    case BuiltinId::Clzll:
    case BuiltinId::Ctz:
    case BuiltinId::Ctzl:
    case BuiltinId::Ctzll:
    case BuiltinId::Ffs:
    case BuiltinId::Ffsl:
    case BuiltinId::Ffsll:
    case BuiltinId::Popcount:
    case BuiltinId::Popcountl:
    case BuiltinId::Popcountll:
    case BuiltinId::Parity:
    case BuiltinId::Parityl:
    case BuiltinId::Parityll:
    case BuiltinId::Bswap16:
    case BuiltinId::Bswap32:
    case BuiltinId::Bswap64:
    case BuiltinId::Bitreverse8:
    case BuiltinId::Bitreverse16:
    case BuiltinId::Bitreverse32:
    case BuiltinId::Bitreverse64:
    case BuiltinId::Rotl8:
    case BuiltinId::Rotl16:
    case BuiltinId::Rotl32:
    case BuiltinId::Rotl64:
    case BuiltinId::Rotr8:
    case BuiltinId::Rotr16:
    case BuiltinId::Rotr32:
    case BuiltinId::Rotr64:
    case BuiltinId::Clrsb:
    case BuiltinId::Clrsbl:
    case BuiltinId::Clrsbll: {
        unsigned bits = 0;
        U128 u = 0, r = 0;
        int operation = builtin_integer_operation(x->builtin_id());

        if (!constant_eval(c, arg[0], &a) || a.kind != ValueKind::Integer)
            return false;
        AstQualifiedType at = node_at(c, arg[0])->ty;
        bits = static_cast<unsigned>(type_size(c, at)) * 8;
        u = static_cast<U128>(constant_truncate(c, a.i, type_unsigned(c, at)));
        v->ice = a.ice;
        if (operation == VfoldRotateLeft || operation == VfoldRotateRight) {
            Value count{};

            if (x->c != 2 || !constant_eval(c, arg[1], &count) ||
                count.kind != ValueKind::Integer)
                return false;
            r = vfold_rotate(u, bits, static_cast<U128>(count.i),
                             operation == VfoldRotateRight);
            v->ice = v->ice && count.ice;
        } else if (!vfold_integer(operation, u, bits, &r)) {
            return false; /* clz and ctz of 0 are undefined */
        }
        v->i = constant_truncate(c, static_cast<I128>(r), x->ty);
        return true;
    }
    default:
        return false;
    }
}

} // namespace cc

} // extern "C++"
