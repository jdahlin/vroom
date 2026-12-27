/*
 * opcode-table.cpp: what goes with the opcode table (include/vir/opcode-table.h): the names of
 * types and condition codes, lookup by name, and the operand types the table implies.
 */
#include "vir-internal.h"

namespace vir
{

/* the table is a constant expression (doc/PLAN-vir-typed-build.md TB0) */
static_assert(vir::opcode_info(vir::Op::Add).operand_kinds[0] ==
                  vir::VirOperandKindT &&
              vir::opcode_info(vir::Op::Add).operand_kinds[2] ==
                  vir::VirOperandKindNone);
static_assert(vir::opcode_info(vir::Op::Icmp).type_mask == vir::VirTypeMaskI32);
static_assert((vir::opcode_info(vir::Op::Fadd).flags_mask &
               vir::VirInsnFlagNsw) == 0);
static_assert(vir::opcode_info(vir::Op::Ret).effects & vir::VirEffectT);
static_assert(vir::opcode_info(vir::Op::TargetFirst).name == nullptr);

const char *const type_names[vir::type_count] = {
    "void",  "i32",   "i64",   "f32",   "f64",   "ptr",   "multi",
    "f32x4", "i32x4", "f64x2", "i64x2", "i16x8", "i64x4", "i64x8"};
const char *const integer_condition_names[10] = {
    "eq", "ne", "slt", "sle", "sgt", "sge", "ult", "ule", "ugt", "uge"};
const char *const float_condition_names[8] = {"oeq", "une", "olt", "ole",
                                              "ogt", "oge", "uno", "one"};

const vir::OpcodeInfo *opcode_find(const char *s, size_t n)
{
    for (uint32_t i = 0; i < std::to_underlying(vir::Op::TargetFirst); i++) {
        const char *nm = vir::opcode_table[i].name;

        if (nm && strlen(nm) == n && !memcmp(nm, s, n))
            return &vir::opcode_table[i];
    }
    return nullptr;
}

bool opcode_is_terminator(vir::Op op)
{
    return (op >= vir::Op::Br && op <= vir::Op::Trap &&
            vir::opcode_info(op).name) ||
           op == vir::Op::Invoke || op == vir::Op::Resume ||
           op == vir::Op::Unwind || op == vir::Op::Longjmp ||
           op == vir::Op::Suspend;
}

uint32_t type_size(vir::Type ty)
{
    if (ty == vir::Type::I32 || ty == vir::Type::F32) {
        return 4;
    }
    if (ty == vir::Type::I64 || ty == vir::Type::F64 || ty == vir::Type::Ptr) {
        return 8;
    }
    if (ty == vir::Type::I64x4) {
        return 32;
    }
    if (ty == vir::Type::I64x8) {
        return 64;
    }
    if (vir::type_is_vector(ty)) {
        return 16;
    }
    return 0;
}

vir::Type operand_type_fixed(vir::Op op, vir::Type ty, uint32_t k)
{
    uint32_t selected = 0;
    if (k > 2) {
        selected = 2;
    } else {
        selected = k;
    }
    /* a constant shift count is T unless its text says otherwise */
    if (selected == 1 &&
        (op == vir::Op::Shl || op == vir::Op::Lshr || op == vir::Op::Ashr))
        return ty;
    switch (vir::opcode_info(op).operand_kinds[selected]) {
    case vir::VirOperandKindT:
        return ty;
    case vir::VirOperandKindI32:
        return vir::Type::I32;
    case vir::VirOperandKindF32:
        return vir::Type::F32;
    case vir::VirOperandKindI64:
    case vir::VirOperandKindConstv:
        return vir::Type::I64;
    case vir::VirOperandKindF64:
        return vir::Type::F64;
    case vir::VirOperandKindPtr:
        return vir::Type::Ptr;
    case vir::VirOperandKindVi:
        return vir::type_vector_integer(ty);
    case vir::VirOperandKindVf:
        return vir::type_vector_float(ty);
    case vir::VirOperandKindElem:
        return vir::type_element(ty);
    case vir::VirOperandKindVlanes: {
        if (ty == vir::Type::I32) {
            return vir::Type::I32x4;
        }
        if (ty == vir::Type::I64) {
            return vir::Type::I64x2;
        }
        if (ty == vir::Type::F32) {
            return vir::Type::F32x4;
        }
        if (ty == vir::Type::F64) {
            return vir::Type::F64x2;
        }
        return vir::Type::Void;
    }
    case vir::VirOperandKindVwide: {
        if (vir::type_size(ty) == 32) {
            return vir::Type::I64x8;
        }
        return vir::Type::I64x4;
    }
    case vir::VirOperandKindVred: {
        if (ty == vir::Type::I32) {
            return vir::Type::I32x4;
        }
        if (ty == vir::Type::I64) {
            return vir::Type::I64x2;
        }
        return vir::Type::Void;
    }
    case vir::VirOperandKindBitc: {
        if (ty == vir::Type::I32) {
            return vir::Type::F32;
        }
        if (ty == vir::Type::F32) {
            return vir::Type::I32;
        }
        if (ty == vir::Type::I64) {
            return vir::Type::F64;
        }
        if (ty == vir::Type::F64) {
            return vir::Type::I64;
        }
        return vir::Type::Void;
    }
    default:
        return vir::Type::Void;
    }
}

} // namespace vir
