/*
 * The value of an integer operation on constants: the simplifier's folding and what
 * steady-parameters works out ahead of it.
 */
#include <bit>

#include "common/constant-arithmetic.h"
#include "../vir-internal.h"
#include "vir/integer-fold.h"

namespace vir
{

uint32_t integer_operands(const vir::Insn &in)
{
    if (in.type != vir::Type::I32 && in.type != vir::Type::I64)
        return 0;
    switch (in.op) {
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        return 2;
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Clz:
    case vir::Op::Ctz:
    case vir::Op::Popcnt:
    case vir::Op::Bswap:
        return 1;
    default:
        return 0;
    }
}

/* clz, ctz, popcnt and bswap of k */
static bool bits_fold(const vir::Insn &in, int64_t k, int64_t *r)
{
    const uint32_t width = 8 * vir::type_size(in.type);
    const uint64_t a = static_cast<uint64_t>(k) << (64 - width) >> (64 - width);

    /* (of no zero: SPEC-vir.md says nothing of what one would give) */
    if (!a && (in.flags & vir::VirInsnFlagNz))
        return false;
    if (in.op == vir::Op::Popcnt)
        *r = std::popcount(a);
    else if (in.op == vir::Op::Bswap)
        *r = static_cast<int64_t>(std::byteswap(a) >> (64 - width));
    else if (!a)
        *r = width;
    else if (in.op == vir::Op::Ctz)
        *r = std::countr_zero(a);
    else
        *r = std::countl_zero(a) - static_cast<int>(64 - width);
    if (in.type == vir::Type::I32)
        *r = static_cast<int32_t>(*r);
    return true;
}

bool integer_fold(const vir::Insn &in, int64_t k, int64_t k2, int64_t *r)
{
    if (!integer_operands(in))
        return false;
    common::IntegerOperation operation{};
    bool is_signed = false, shift = false;

    if (in.op == vir::Op::Clz || in.op == vir::Op::Ctz ||
        in.op == vir::Op::Popcnt || in.op == vir::Op::Bswap)
        return bits_fold(in, k, r);
    switch (in.op) {
    case vir::Op::Add:
        operation = common::IntegerOperation::Add;
        break;
    case vir::Op::Sub:
        operation = common::IntegerOperation::Subtract;
        break;
    case vir::Op::And:
        operation = common::IntegerOperation::And;
        break;
    case vir::Op::Or:
        operation = common::IntegerOperation::Or;
        break;
    case vir::Op::Xor:
        operation = common::IntegerOperation::Xor;
        break;
    case vir::Op::Mul:
        operation = common::IntegerOperation::Multiply;
        break;
    case vir::Op::Sdiv:
        operation = common::IntegerOperation::Divide;
        is_signed = true;
        break;
    case vir::Op::Udiv:
        operation = common::IntegerOperation::Divide;
        break;
    case vir::Op::Srem:
        operation = common::IntegerOperation::Remainder;
        is_signed = true;
        break;
    case vir::Op::Urem:
        operation = common::IntegerOperation::Remainder;
        break;
    case vir::Op::Shl:
        operation = common::IntegerOperation::ShiftLeft;
        shift = true;
        break;
    case vir::Op::Lshr:
        operation = common::IntegerOperation::ShiftRight;
        shift = true;
        break;
    case vir::Op::Ashr:
        operation = common::IntegerOperation::ShiftRight;
        is_signed = true;
        shift = true;
        break;
    case vir::Op::Neg:
        operation = common::IntegerOperation::Negate;
        break;
    case vir::Op::Not:
        operation = common::IntegerOperation::Complement;
        break;
    default:
        return false;
    }
    common::IntegerType type{.bits = 8 * vir::type_size(in.type),
                             .is_signed = is_signed};
    /* (VIR's shifts read their count modulo the width) */
    if (shift)
        k2 &= type.bits - 1;
    common::Int128 left = k, right = k2;
    left = common::integer_extend(type, static_cast<common::UInt128>(left));
    if (!shift)
        right =
            common::integer_extend(type, static_cast<common::UInt128>(right));
    common::IntegerResult result =
        common::integer_operate(operation, type, left, right);
    bool division = operation == common::IntegerOperation::Divide ||
                    operation == common::IntegerOperation::Remainder;
    /* (sdiv and srem of the least value by -1 trap on x86) */
    common::Int128 least = -(static_cast<common::Int128>(1) << (type.bits - 1));
    if (division && (!right || (is_signed && right == -1 && left == least)))
        return false;
    if (result.trapped)
        return false;
    *r = static_cast<int64_t>(result.value);
    if (in.type == vir::Type::I32)
        *r = static_cast<int32_t>(*r);
    return true;
}

bool constant_fold(const vir::Function *f, const vir::Insn &in, int64_t k,
                   int64_t k2, int64_t *r)
{
    if (in.op == vir::Op::Icmp) {
        *r = compare_constants(in.flags & 15, f->insns[in.a].type, k, k2);
        return true;
    }
    if (in.op == vir::Op::Trunc) {
        *r = static_cast<int32_t>(k);
        return true;
    }
    if (in.op == vir::Op::Ext) {
        const uint32_t shift = 64 - (8U << vir::insn_width_log2(in.flags));
        const uint64_t high = static_cast<uint64_t>(k) << shift;

        *r = static_cast<int64_t>(high >> shift);
        if (in.flags & vir::VirInsnFlagMs)
            *r = static_cast<int64_t>(high) >> shift;
        return true;
    }
    return integer_fold(in, k, k2, r);
}

} // namespace vir
