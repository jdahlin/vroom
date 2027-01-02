/*
 * translate.cpp: a VIR function as Alive2's IR (translate.h; the mapping and what it leaves out are in
 * doc/PLAN-vir-alive2.md).
 *
 * VIR's values are concrete (SPEC-vir.md 5.1) and its undefined behaviour is immediate (7.2), where
 * Alive2 has LLVM's poison and undef.  So nothing here may leave a poison value behind: an operation
 * that can make one is followed by an assumption that it did not (well_defined), and a value read from
 * memory, whose bytes may never have been written, is frozen byte by byte.
 *
 * What VIR does not define (an x86 instruction, a CRC) becomes a call of an unknown function of its
 * operands, named by the opcode, the flags and the immediates: a proof holds whatever the function is,
 * a failure may be the abstraction's and is reported as such.
 */
#include "translate.h"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <utility>

#include "ir/constant.h"
#include "ir/instr.h"

namespace virprove
{
namespace
{

using IR::BinOp;
using IR::ConversionOp;
using IR::FnAttrs;
using IR::ParamAttrs;
using IR::Value;

/* ---- types: Alive2 compares them by address, so there is one of each ---- */

IR::Type &int_type(unsigned bits)
{
    static std::map<unsigned, IR::IntType> types;
    return types.try_emplace(bits, "i" + std::to_string(bits), bits)
        .first->second;
}

IR::Type &pointer_type()
{
    static IR::PtrType type(0);
    return type;
}

IR::Type &float_type(unsigned bits)
{
    static IR::FloatType half("half", IR::FloatType::Half);
    static IR::FloatType single("float", IR::FloatType::Float);
    static IR::FloatType wide("double", IR::FloatType::Double);
    if (bits == 16)
        return half;
    if (bits == 32)
        return single;
    return wide;
}

IR::Type &vector_type(unsigned lanes, IR::Type &lane)
{
    static std::map<std::pair<unsigned, IR::Type *>, IR::VectorType> types;
    std::string name =
        "<" + std::to_string(lanes) + " x " + lane.toString() + ">";
    return types
        .try_emplace(std::pair{lanes, &lane}, std::move(name), lanes, lane)
        .first->second;
}

IR::Type &struct_type(const std::vector<IR::Type *> &members)
{
    static std::map<std::vector<IR::Type *>, IR::StructType> types;
    std::string name = "{";
    for (IR::Type *member : members)
        name += member->toString() + ",";
    name += "}";
    return types
        .try_emplace(members, std::move(name), std::vector<IR::Type *>(members),
                     std::vector<bool>(members.size(), false))
        .first->second;
}

struct Lanes {
    unsigned count;
    unsigned bits; /* of a lane */
    bool is_float;
};

Lanes lanes_of(vir::Type type)
{
    switch (type) {
    case vir::Type::F32x4:
        return {.count = 4, .bits = 32, .is_float = true};
    case vir::Type::I32x4:
        return {.count = 4, .bits = 32, .is_float = false};
    case vir::Type::F64x2:
        return {.count = 2, .bits = 64, .is_float = true};
    case vir::Type::I64x2:
        return {.count = 2, .bits = 64, .is_float = false};
    case vir::Type::I16x8:
        return {.count = 8, .bits = 16, .is_float = false};
    case vir::Type::I64x4:
        return {.count = 4, .bits = 64, .is_float = false};
    case vir::Type::I64x8:
        return {.count = 8, .bits = 64, .is_float = false};
    default:
        throw Unsupported("type");
    }
}

IR::Type &lane_type(Lanes lanes)
{
    if (lanes.is_float)
        return float_type(lanes.bits);
    return int_type(lanes.bits);
}

IR::Type &type_of(vir::Type type)
{
    switch (type) {
    case vir::Type::Void:
        return IR::Type::voidTy;
    case vir::Type::I32:
        return int_type(32);
    case vir::Type::I64:
        return int_type(64);
    case vir::Type::F32:
        return float_type(32);
    case vir::Type::F64:
        return float_type(64);
    case vir::Type::Ptr:
        return pointer_type();
    default:
        const Lanes lanes = lanes_of(type);
        return vector_type(lanes.count, lane_type(lanes));
    }
}

vir::Type type_of_class(uint32_t piece_class)
{
    switch (piece_class) {
    case vir::VirClassInt:
        return vir::Type::I64;
    case vir::VirClassF32:
        return vir::Type::F32;
    case vir::VirClassF64:
        return vir::Type::F64;
    default:
        throw Unsupported("vector piece");
    }
}

/* the 64 bits of a constant's fields b and c */
uint64_t constant_bits(const vir::Insn &in)
{
    return uint64_t{in.c} << 32 | in.b;
}

/* An integer as `factor` times the address of a pointer, plus constants and other values; without a pointer in it, all
   of these */
struct AddressSum {
    std::map<uint32_t, uint64_t>
        factors; /* by value; of a `p2i`, by its pointer */
    uint64_t constant = 0;
    bool operator==(const AddressSum &) const = default;
};

AddressSum sum_combine(const AddressSum &a, const AddressSum &b,
                       uint64_t factor)
{
    AddressSum sum = a;
    sum.constant += factor * b.constant;
    for (const auto &[value, count] : b.factors) {
        const uint64_t total = sum.factors[value] += factor * count;
        if (!total)
            sum.factors.erase(value);
    }
    return sum;
}

/* What v is, whatever values its operands hold: the operations that leave a number as it was are looked through (6.7),
   depth of them.
   (A pointer's own value id and a number's cannot meet: they are different instructions.) */
AddressSum address_sum(const vir::Function &f, uint32_t v, unsigned depth)
{
    const vir::Insn &in = f.insns[v];
    const AddressSum itself = {.factors = {{v, 1}}};
    if (in.type != vir::Type::I64 || !depth)
        return itself;
    if (in.op == vir::Op::Iconst)
        return {.constant = constant_bits(in)};
    if (in.op == vir::Op::P2i)
        return {.factors = {{in.a, 1}}};
    if (in.op == vir::Op::Ext && vir::insn_width_log2(in.flags) == 3)
        return address_sum(f, in.a, depth - 1);
    if (in.op == vir::Op::Neg)
        return sum_combine({}, address_sum(f, in.a, depth - 1), -uint64_t{1});
    if (in.op == vir::Op::Add)
        return sum_combine(address_sum(f, in.a, depth - 1),
                           address_sum(f, in.b, depth - 1), 1);
    if (in.op == vir::Op::Sub)
        return sum_combine(address_sum(f, in.a, depth - 1),
                           address_sum(f, in.b, depth - 1), -uint64_t{1});
    if (in.op == vir::Op::Select) {
        const AddressSum chosen = address_sum(f, in.b, depth - 1);
        if (chosen == address_sum(f, in.c, depth - 1))
            return chosen;
        return itself;
    }
    /* the rest by a constant */
    if (in.op != vir::Op::Mul && in.op != vir::Op::Shl &&
        in.op != vir::Op::And && in.op != vir::Op::Or &&
        in.op != vir::Op::Xor && in.op != vir::Op::Sdiv &&
        in.op != vir::Op::Udiv && in.op != vir::Op::Lshr &&
        in.op != vir::Op::Ashr)
        return itself;
    const AddressSum right = address_sum(f, in.b, depth - 1);
    if (!right.factors.empty())
        return itself;
    const uint64_t constant = right.constant;
    switch (in.op) {
    case vir::Op::And:
        if (constant == UINT64_MAX)
            return address_sum(f, in.a, depth - 1);
        return itself;
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        if (!constant)
            return address_sum(f, in.a, depth - 1);
        return itself;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
        if (constant == 1)
            return address_sum(f, in.a, depth - 1);
        return itself;
    default:
        break;
    }
    /* times a constant, or an exact quotient's own divisor again */
    uint64_t factor = constant;
    if (in.op == vir::Op::Shl) {
        if (constant > 63)
            return itself;
        factor = uint64_t{1} << constant;
    }
    const vir::Insn &quotient = f.insns[in.a];
    if (quotient.flags & vir::VirInsnFlagExact) {
        const AddressSum by = address_sum(f, quotient.b, depth - 1);
        const bool divides =
            quotient.op == vir::Op::Sdiv || quotient.op == vir::Op::Udiv;
        const bool shifts =
            quotient.op == vir::Op::Lshr || quotient.op == vir::Op::Ashr;
        if (by.factors.empty() && ((divides && by.constant == factor) ||
                                   (shifts && by.constant < 64 &&
                                    uint64_t{1} << by.constant == factor)))
            return address_sum(f, quotient.a, depth - 1);
    }
    return sum_combine({}, address_sum(f, in.a, depth - 1), factor);
}

/* The pointer whose address `i2p` in reads, passed on or computed on to the same number whatever the other operands hold
   (6.7), where that is based on one slot or symbol (a parameter, a pointer from memory, a call's result and an `i2p` are
   based on the exposed set, as any `i2p` is); 0: it reads something else */
uint32_t round_trip(const vir::Function &f, const vir::Insn &in)
{
    const AddressSum sum = address_sum(f, in.a, 8);
    if (sum.constant || sum.factors.size() != 1 ||
        sum.factors.begin()->second != 1)
        return 0;
    const uint32_t pointer = sum.factors.begin()->first;
    if (f.insns[pointer].type != vir::Type::Ptr)
        return 0;
    uint32_t root = pointer;
    while (f.insns[root].op == vir::Op::Ptradd)
        root = f.insns[root].a;
    const vir::Op op = f.insns[root].op;
    if (op == vir::Op::Param || op == vir::Op::I2p || op == vir::Op::Call ||
        op == vir::Op::Load)
        return 0;
    return pointer;
}

/* The only pointer whose address, once, is in the sum that `i2p` in reads; 0: there is none or another too */
uint32_t summed_pointer(const vir::Function &f, const vir::Insn &in)
{
    uint32_t pointer = 0;
    for (const auto &[value, count] : address_sum(f, in.a, 8).factors) {
        if (f.insns[value].type != vir::Type::Ptr)
            continue;
        if (pointer || count != 1)
            return 0;
        pointer = value;
    }
    return pointer;
}

/* how many bytes a load or store moves */
unsigned access_bytes(vir::Type value_type, uint32_t flags)
{
    if (vir::type_is_vector(value_type)) {
        const Lanes lanes = lanes_of(value_type);
        return lanes.count * lanes.bits / 8;
    }
    return 1u << vir::insn_width_log2(flags);
}

/* ---- the signature's groups ---- */

struct Group {
    uint32_t word0, word1;
};

Group signature_group(const vir::Function &f, uint32_t signature,
                      uint32_t group)
{
    /* the header, the result group, then the arguments' */
    uint32_t at = signature + 1;
    if (group != vir::GROUP_RESULT)
        at += 2 + 2 * group;
    return {.word0 = f.extra[at], .word1 = f.extra[at + 1]};
}

/* an integer of at most 4 bytes in a register, which leaves the upper half unspecified (9) */
bool is_word(const Group &group)
{
    const uint32_t size = vir::group_size(group.word1);
    return vir::group_kind(group.word0) == vir::VirGroupReg &&
           vir::group_piece_count(group.word0) == 1 &&
           vir::group_class(group.word0, 0) == vir::VirClassInt && size &&
           size <= 4;
}

/* ---- a function ---- */

class Translator
{
  public:
    Translator(const vir::Function &function, const vir::Unit &unit,
               const std::vector<uint32_t> &slot_ids,
               const Interface &interface)
        : f_(function), u_(unit), interface_(interface), slot_ids_(slot_ids),
          values_(function.insn_count), slots_(function.slot_count)
    {
    }

    IR::Function run();

  private:
    const vir::Function &f_;
    const vir::Unit &u_;
    const Interface &interface_;
    const std::vector<uint32_t> &slot_ids_;
    IR::Function out_;
    IR::BasicBlock *block_ = nullptr;
    std::vector<Value *> values_; /* per VIR value; null for a constant */
    std::vector<Value *> slots_;
    std::map<std::pair<uint32_t, uint32_t>, Value *> pieces_; /* `proj`s */
    std::map<std::pair<uint32_t, uint32_t>, Value *> params_;
    std::map<const Value *, Value *>
        float_bits_; /* by float, what it was made of bit by bit */
    std::map<std::pair<IR::Type *, std::string>, Value *> constants_;
    std::map<std::string, Value *> globals_;
    std::map<uint32_t, Value *> shared_slots_; /* by the slot's id */
    std::string value_name_; /* of the VIR instruction being translated */
    unsigned temporary_ = 0;

    std::string fresh()
    {
        return value_name_ + "." + std::to_string(temporary_++);
    }
    template <typename T, typename... Args>
    Value &make(IR::Type &type, Args &&...args)
    {
        auto instruction =
            std::make_unique<T>(type, fresh(), std::forward<Args>(args)...);
        Value &result = *instruction;
        block_->addInstr(std::move(instruction));
        return result;
    }
    template <typename T, typename... Args> void effect(Args &&...args)
    {
        block_->addInstr(std::make_unique<T>(std::forward<Args>(args)...));
    }

    const vir::Insn &insn(uint32_t v) const
    {
        return f_.insns[v];
    }
    std::string block_name(uint32_t b) const
    {
        return "b" + std::to_string(b);
    }
    IR::BasicBlock &block(uint32_t b)
    {
        return out_.getBB(block_name(b));
    }

    Value &integer(IR::Type &type, uint64_t v);
    Value &floating(IR::Type &type, uint64_t bits);
    Value &aggregate(IR::Type &type, std::vector<Value *> &&members);
    Value &zero(IR::Type &type);
    Value &splat(IR::Type &type, Value &member);
    Value &constant(const vir::Insn &in);
    Value &offset(Value &pointer, int64_t bytes);
    Value &use(uint32_t v);
    Value &convert(Value &v, IR::Type &type, ConversionOp::Op op);
    Value &resize(Value &v, unsigned bits, bool is_signed);
    Value &truth(uint32_t v);
    Value &boolean(Value &bit);
    Value &shift_count(uint32_t v, unsigned bits);
    Value &well_defined(Value &v);
    Value &binary(BinOp::Op op, Value &a, Value &b, unsigned flags = 0);
    Value &float_binary(IR::FpBinOp::Op op, Value &a, Value &b);
    Value &float_unary(IR::FpUnaryOp::Op op, Value &a);
    Value &select(Value &condition, Value &a, Value &b);
    Value &compare(IR::ICmp::Cond condition, Value &a, Value &b);
    Value &float_compare(uint32_t code, Value &a, Value &b);
    Value &call(IR::Type &type, std::string name, FnAttrs attributes,
                const std::vector<std::pair<Value *, ParamAttrs>> &arguments,
                Value *callee = nullptr);

    void interface_make();
    void slots_make();
    void insn_translate(uint32_t v);
    Value &exposed(Value &value, const vir::Insn &in);
    Value &sum_into(uint32_t pointer, const AddressSum &sum);
    Value &parameter(const vir::Insn &in);
    Value *value_translate(const vir::Insn &in, uint32_t v);
    Value *vector_translate(const vir::Insn &in);
    Value &division(const vir::Insn &in, BinOp::Op op);
    void assume_aligned(uint32_t v, uint64_t claim);
    uint64_t aligned(uint32_t v, uint64_t claim);
    uint32_t folded_round_trip(const vir::Insn &in) const;
    Value &load(const vir::Insn &in);
    void store(const vir::Insn &in);
    Value *event(const vir::Insn &in, uint32_t v);
    Value &argument(const vir::Insn &call, uint32_t at);
    Value *library_call(const vir::Insn &in);
    void function_call(const vir::Insn &in, uint32_t v);
    Value &opaque(const vir::Insn &in);
    void unreachable();
    void branch(const vir::Insn &in);
    void switch_translate(const vir::Insn &in, uint32_t from);
    void ret(const vir::Insn &in);
};

/* ---- constants and small helpers ---- */

Value &Translator::integer(IR::Type &type, uint64_t v)
{
    std::string text = std::to_string(static_cast<int64_t>(v));
    Value *&known = constants_[{&type, text}];
    if (!known) {
        auto made =
            std::make_unique<IR::IntConst>(type, static_cast<int64_t>(v));
        known = made.get();
        out_.addConstant(std::move(made));
    }
    return *known;
}

Value &Translator::floating(IR::Type &type, uint64_t bits)
{
    Value *&known = constants_[{&type, std::to_string(bits)}];
    if (!known) {
        auto made =
            std::make_unique<IR::FloatConst>(type, std::to_string(bits), true);
        known = made.get();
        out_.addConstant(std::move(made));
    }
    return *known;
}

/* Alive2's aggregates hold constants only: another member is inserted where it is used */
Value &Translator::aggregate(IR::Type &type, std::vector<Value *> &&members)
{
    std::vector<Value *> constant_members = members;
    for (Value *&member : constant_members) {
        if (!dynamic_cast<IR::Constant *>(member))
            member = &zero(member->getType());
    }
    auto made =
        std::make_unique<IR::AggregateValue>(type, std::move(constant_members));
    Value *result = made.get();
    out_.addConstant(std::move(made));
    for (size_t k = 0; k < members.size(); k++) {
        if (dynamic_cast<IR::Constant *>(members[k]))
            continue;
        const auto at = static_cast<unsigned>(k);
        if (type.isVectorType()) {
            result = &make<IR::InsertElement>(type, *result, *members[k],
                                              integer(int_type(32), at));
            continue;
        }
        auto insert = std::make_unique<IR::InsertValue>(type, fresh(), *result,
                                                        *members[k]);
        insert->addIdx(at);
        result = insert.get();
        block_->addInstr(std::move(insert));
    }
    return *result;
}

Value &Translator::zero(IR::Type &type)
{
    if (type.isIntType())
        return integer(type, 0);
    if (type.isFloatType())
        return floating(type, 0);
    if (const IR::AggregateType *lanes = type.getAsAggregateType()) {
        std::vector<Value *> members;
        for (unsigned k = 0; k < lanes->numElementsConst(); k++)
            members.push_back(&zero(lanes->getChild(k)));
        return aggregate(type, std::move(members));
    }
    auto made = std::make_unique<IR::NullPointerValue>(type);
    Value &result = *made;
    out_.addConstant(std::move(made));
    return result;
}

Value &Translator::splat(IR::Type &type, Value &member)
{
    const unsigned lanes = type.getAsAggregateType()->numElementsConst();
    return aggregate(type, std::vector<Value *>(lanes, &member));
}

Value &Translator::offset(Value &pointer, int64_t bytes)
{
    if (!bytes)
        return pointer;
    auto gep = std::make_unique<IR::GEP>(pointer_type(), fresh(), pointer,
                                         false, false, false);
    gep->addIdx(1, integer(int_type(64), static_cast<uint64_t>(bytes)));
    Value &result = *gep;
    block_->addInstr(std::move(gep));
    return result;
}

Value &Translator::constant(const vir::Insn &in)
{
    const uint64_t bits = constant_bits(in);
    switch (in.op) {
    case vir::Op::Iconst:
        if (in.type != vir::Type::Ptr) {
            if (in.type == vir::Type::I32)
                return integer(int_type(32), static_cast<uint64_t>(int64_t{
                                                 static_cast<int32_t>(in.b)}));
            return integer(int_type(64), bits);
        }
        return make<ConversionOp>(pointer_type(), integer(int_type(64), bits),
                                  ConversionOp::Int2Ptr);
    case vir::Op::Fconst:
        return floating(type_of(in.type), bits);
    case vir::Op::Symaddr:
        return offset(*globals_.at(u_.symbols[in.a].name),
                      static_cast<int64_t>(bits));
    case vir::Op::Slotaddr:
        return offset(*slots_[in.a], static_cast<int64_t>(bits));
    default:
        throw Unsupported("labeladdr");
    }
}

Value &Translator::use(uint32_t v)
{
    if (v < f_.constant_count)
        return constant(insn(v));
    if (!values_[v])
        throw Unsupported("value used before its definition");
    return *values_[v];
}

Value &Translator::convert(Value &v, IR::Type &type, ConversionOp::Op op)
{
    if (&v.getType() == &type)
        return v;
    if (op != ConversionOp::BitCast)
        return make<ConversionOp>(type, v, op);
    /* (`bitcast` and a move keep every bit, where Alive2 lets a float that is no number change them) */
    const auto bits = float_bits_.find(&v);
    if (bits != float_bits_.end())
        return convert(*bits->second, type, op);
    Value &made = make<ConversionOp>(type, v, op);
    if (type.isFloatType() && !v.getType().isFloatType())
        float_bits_[&made] = &v;
    return made;
}

/* an integer in `bits` bits */
Value &Translator::resize(Value &v, unsigned bits, bool is_signed)
{
    if (v.bits() > bits)
        return convert(v, int_type(bits), ConversionOp::Trunc);
    if (is_signed)
        return convert(v, int_type(bits), ConversionOp::SExt);
    return convert(v, int_type(bits), ConversionOp::ZExt);
}

/* a condition operand: any integer, true when not 0 (4.2) */
Value &Translator::truth(uint32_t v)
{
    Value &condition = use(v);
    return compare(IR::ICmp::NE, condition, integer(condition.getType(), 0));
}

/* a comparison's i32 result */
Value &Translator::boolean(Value &bit)
{
    return convert(bit, int_type(32), ConversionOp::ZExt);
}

/* a count modulo the width (7.3: only its low bits are read) */
Value &Translator::shift_count(uint32_t v, unsigned bits)
{
    if (insn(v).op == vir::Op::Iconst)
        return integer(int_type(bits), insn(v).b & (bits - 1));
    Value &count = resize(use(v), bits, false);
    return binary(BinOp::And, count, integer(int_type(bits), bits - 1));
}

/* v, whose being poison is undefined behaviour here and now */
Value &Translator::well_defined(Value &v)
{
    effect<IR::Assume>(v, IR::Assume::WellDefined);
    return v;
}

Value &Translator::binary(BinOp::Op op, Value &a, Value &b, unsigned flags)
{
    Value &result = make<BinOp>(a.getType(), a, b, op, flags);
    if (flags)
        return well_defined(result);
    return result;
}

Value &Translator::float_binary(IR::FpBinOp::Op op, Value &a, Value &b)
{
    return make<IR::FpBinOp>(a.getType(), a, b, op, IR::FastMathFlags(),
                             IR::FpRoundingMode(), IR::FpExceptionMode());
}

Value &Translator::float_unary(IR::FpUnaryOp::Op op, Value &a)
{
    return make<IR::FpUnaryOp>(a.getType(), a, op, IR::FastMathFlags(),
                               IR::FpRoundingMode(), IR::FpExceptionMode());
}

Value &Translator::select(Value &condition, Value &a, Value &b)
{
    return make<IR::Select>(a.getType(), condition, a, b);
}

/* a type with a's lanes, one bit each */
IR::Type &bits_type(const Value &a)
{
    if (const IR::AggregateType *lanes = a.getType().getAsAggregateType())
        return vector_type(lanes->numElementsConst(), int_type(1));
    return int_type(1);
}

Value &Translator::compare(IR::ICmp::Cond condition, Value &a, Value &b)
{
    return make<IR::ICmp>(bits_type(a), condition, a, b);
}

Value &Translator::float_compare(uint32_t code, Value &a, Value &b)
{
    /* fcmp's codes (7.3): oeq une olt ole ogt oge uno one */
    static constexpr std::array<IR::FCmp::Cond, 8> conditions = {
        IR::FCmp::OEQ, IR::FCmp::UNE, IR::FCmp::OLT, IR::FCmp::OLE,
        IR::FCmp::OGT, IR::FCmp::OGE, IR::FCmp::UNO, IR::FCmp::ONE};
    return make<IR::FCmp>(bits_type(a), conditions[code & 7], a, b,
                          IR::FastMathFlags(), IR::FpExceptionMode(), false);
}

IR::ICmp::Cond integer_condition(const vir::Insn &in)
{
    switch (vir::int_condition(&in)) {
    case vir::IntCondition::Eq:
        return IR::ICmp::EQ;
    case vir::IntCondition::Ne:
        return IR::ICmp::NE;
    case vir::IntCondition::Slt:
        return IR::ICmp::SLT;
    case vir::IntCondition::Sle:
        return IR::ICmp::SLE;
    case vir::IntCondition::Sgt:
        return IR::ICmp::SGT;
    case vir::IntCondition::Sge:
        return IR::ICmp::SGE;
    case vir::IntCondition::Ult:
        return IR::ICmp::ULT;
    case vir::IntCondition::Ule:
        return IR::ICmp::ULE;
    case vir::IntCondition::Ugt:
        return IR::ICmp::UGT;
    case vir::IntCondition::Uge:
        return IR::ICmp::UGE;
    }
    throw Unsupported("condition code");
}

Value &
Translator::call(IR::Type &type, std::string name, FnAttrs attributes,
                 const std::vector<std::pair<Value *, ParamAttrs>> &arguments,
                 Value *callee)
{
    attributes.set(FnAttrs::NoUndef);
    auto made = std::make_unique<IR::FnCall>(type, fresh(), std::move(name),
                                             std::move(attributes), callee);
    for (const auto &[value, argument] : arguments) {
        ParamAttrs with = argument;
        with.set(ParamAttrs::NoUndef);
        made->addArg(*value, std::move(with));
    }
    Value &result = *made;
    block_->addInstr(std::move(made));
    return result;
}

/* the attributes of an operation that VIR defines no further: it returns, and touches no memory */
FnAttrs pure_attributes()
{
    FnAttrs attributes;
    attributes.set(FnAttrs::WillReturn);
    attributes.set(FnAttrs::NoThrow);
    attributes.mem.setNoAccess();
    return attributes;
}

/* ... of an observable event: a volatile access, which is one by its address and value alone, or an atomic
   operation, from which on another thread's writes may be seen, and ours by it (10.3) */
FnAttrs event_attributes(bool is_atomic)
{
    /* (not WillReturn: such a call may be left out) */
    FnAttrs attributes;
    attributes.set(FnAttrs::NoThrow);
    attributes.set(FnAttrs::NoFree);
    attributes.mem.setCanOnlyAccess(IR::MemoryAccess::Inaccessible);
    if (is_atomic)
        attributes.mem.setFullAccess();
    return attributes;
}

/* ---- the function's interface ---- */

void Translator::interface_make()
{
    for (const GlobalSymbol &global : interface_.globals) {
        auto made = std::make_unique<IR::GlobalVariable>(
            pointer_type(), "@" + global.name, 0, global.align,
            global.is_function || global.is_literal, true, global.is_function);
        globals_[global.name] = made.get();
        out_.addConstant(std::move(made));
    }
    for (const auto &[id, slot] : interface_.slots) {
        if (!interface_.is_shared(id))
            continue;
        auto made = std::make_unique<IR::GlobalVariable>(
            pointer_type(), "@slot." + std::to_string(id), slot.size,
            slot.align, false, false);
        shared_slots_[id] = made.get();
        out_.addConstant(std::move(made));
    }
    const uint32_t header = f_.extra[f_.signature];
    if (vir::signature_is_variadic(header))
        throw Unsupported("variadic function");
    const auto add = [&](uint32_t group, uint32_t piece, IR::Type &type,
                         ParamAttrs attributes) {
        auto made = std::make_unique<IR::Input>(
            type, "%p" + std::to_string(group) + "." + std::to_string(piece));
        attributes.set(ParamAttrs::NoUndef);
        made->setAttributes(std::move(attributes));
        params_[{group, piece}] = made.get();
        out_.addInput(std::move(made));
    };
    const Group result = signature_group(f_, f_.signature, vir::GROUP_RESULT);
    if (vir::group_kind(result.word0) == vir::VirGroupSret)
        add(vir::GROUP_RESULT, 0, pointer_type(), {});
    for (uint32_t g = 0; g < vir::signature_group_count(header); g++) {
        const Group group = signature_group(f_, f_.signature, g);
        if (vir::group_kind(group.word0) == vir::VirGroupMem) {
            const auto shared = shared_slots_.find(memory_parameter_id(g));
            if (shared != shared_slots_.end()) {
                params_[{g, 0}] = shared->second;
                continue;
            }
            /* the callee's own copy */
            ParamAttrs attributes;
            attributes.set(ParamAttrs::ByVal);
            attributes.set(ParamAttrs::Align);
            attributes.blockSize = vir::group_size(group.word1);
            attributes.align = std::max<uint64_t>(
                uint64_t{1} << vir::group_align_log2(group.word1), 8);
            add(g, 0, pointer_type(), attributes);
            continue;
        }
        for (uint32_t p = 0; p < vir::group_piece_count(group.word0); p++) {
            const auto known = interface_.parameters.find({g, p});
            vir::Type type = vir::Type::I64; /* (neither function reads it) */
            if (known != interface_.parameters.end())
                type = known->second;
            add(g, p, type_of(type), {});
        }
    }
    if (interface_.results.size() == 1 && interface_.result_bits) {
        out_.setType(int_type(interface_.result_bits));
    } else if (interface_.results.size() == 1) {
        out_.setType(type_of(interface_.results[0]));
    } else if (interface_.results.size() > 1) {
        std::vector<IR::Type *> members;
        for (vir::Type member : interface_.results)
            members.push_back(&type_of(member));
        out_.setType(struct_type(members));
    }
}

void Translator::slots_make()
{
    value_name_ = "%slot";
    for (uint32_t s = 0; s < f_.slot_count; s++) {
        const vir::Slot &slot = f_.slot[s];
        const auto shared = shared_slots_.find(interface_.id_of(slot_ids_, s));
        if (shared != shared_slots_.end()) {
            slots_[s] = shared->second;
            continue;
        }
        slots_[s] =
            &make<IR::Alloc>(pointer_type(), integer(int_type(64), slot.size),
                             nullptr, uint64_t{slot.align});
    }
}

/* ---- memory ---- */

/* undefined here, on this path, unless the address v is so aligned */
void Translator::assume_aligned(uint32_t v, uint64_t claim)
{
    if (claim > 1) {
        IR::Type &word = int_type(64);
        Value &address =
            make<ConversionOp>(word, use(v), ConversionOp::Ptr2Addr);
        Value &low = binary(BinOp::And, address, integer(word, claim - 1));
        effect<IR::Assume>(compare(IR::ICmp::EQ, low, integer(word, 0)),
                           IR::Assume::AndNonPoison);
    }
}

/* An access at v claims this alignment: a promise, undefined where it is false.  Returns the claim to put on
   the access.  Alive2 settles it from the declared alignment of a slot, and from the number of an address
   that is raw (`exposed`).  Of a symbol's address it takes the declared alignment to be the exact one,
   where the unit declares none: beyond what the source function is sure of (GlobalSymbol::align) the claim is
   assumed of the address here, on this path. */
uint64_t Translator::aligned(uint32_t v, uint64_t claim)
{
    uint32_t root = v;
    uint64_t at = 0;
    bool is_constant = true;
    while (true) {
        /* (a round trip that folds is the pointer it began with, no address of its own) */
        const uint32_t pointer = folded_round_trip(insn(root));
        if (pointer)
            root = pointer;
        if (insn(root).op != vir::Op::Ptradd)
            break;
        const vir::Insn &step = insn(insn(root).b);
        if (step.op == vir::Op::Iconst)
            at += constant_bits(step);
        else
            is_constant = false;
        root = insn(root).a;
    }
    const vir::Insn &base = insn(root);
    if (base.op == vir::Op::Slotaddr || base.op == vir::Op::Param ||
        base.op == vir::Op::I2p ||
        (base.op == vir::Op::Load && interface_.pointers_are_words))
        return claim;
    if (base.op == vir::Op::Symaddr && is_constant &&
        (at + constant_bits(base)) % claim == 0) {
        for (const GlobalSymbol &global : interface_.globals) {
            if (global.name == u_.symbols[base.a].name && global.align >= claim)
                return claim;
        }
    }
    assume_aligned(v, claim);
    return 1;
}

/* round_trip() where it folds; 0: in is another instruction, or stays a pointer to anything exposed */
uint32_t Translator::folded_round_trip(const vir::Insn &in) const
{
    if (in.op != vir::Op::I2p || (in.flags & vir::VirInsnFlagExposed) ||
        !interface_.round_trips_fold())
        return 0;
    return round_trip(f_, in);
}

/* The bytes at an address as an integer of `bytes` bytes.  A byte nobody wrote is any value, but one
   value (6.1): each is frozen on its own, so that the written bytes beside it keep theirs.  Where every
   access of both functions has one width there is no half-written word, and the word is read whole,
   which Alive2 then models as one large byte.

   A pointer read from memory is an address into the exposed objects, and writing one there exposes its
   object (6.3, 6.4): `i2p` and `p2i` of an integer in memory.  Alive2 can keep the pointer itself, which is
   easier for Z3, but then an integer read as a pointer points nowhere: that is for pairs that do not mix
   the two (Interface::pointers_are_words). */
Value &Translator::load(const vir::Insn &in)
{
    const unsigned bytes = access_bytes(in.type, in.flags);
    const uint64_t align =
        aligned(in.a, uint64_t{1} << vir::insn_align_log2(in.flags));
    Value &pointer = use(in.a);
    vir::Type read_as = in.type;
    if (read_as == vir::Type::Ptr)
        read_as = vir::Type::I64;
    IR::Type &type = type_of(read_as);
    if (in.type == vir::Type::Ptr && !interface_.pointers_are_words) {
        Value &read = make<IR::Load>(pointer_type(), pointer, align);
        return make<IR::Freeze>(pointer_type(), read);
    }
    const bool scalar = !vir::type_is_vector(in.type);
    if (interface_.one_width || bytes == 1) {
        IR::Type *read_type = &type;
        if (read_as == vir::Type::I32 || read_as == vir::Type::I64)
            read_type = &int_type(8 * bytes);
        Value &read = make<IR::Load>(*read_type, pointer, align);
        Value &frozen = make<IR::Freeze>(*read_type, read);
        if (in.type == vir::Type::Ptr)
            return convert(frozen, pointer_type(), ConversionOp::Int2Ptr);
        if (read_type == &type)
            return frozen;
        return resize(frozen, type.bits(), in.flags & vir::VirInsnFlagMs);
    }
    IR::Type &array = vector_type(bytes, int_type(8));
    Value &read = make<IR::Load>(array, pointer, align);
    Value &frozen = make<IR::Freeze>(array, read);
    if (!scalar || in.type == vir::Type::F32 || in.type == vir::Type::F64)
        return convert(frozen, type, ConversionOp::BitCast);
    Value &word = convert(frozen, int_type(8 * bytes), ConversionOp::BitCast);
    if (in.type == vir::Type::Ptr)
        return convert(word, pointer_type(), ConversionOp::Int2Ptr);
    return resize(word, type.bits(), in.flags & vir::VirInsnFlagMs);
}

void Translator::store(const vir::Insn &in)
{
    const vir::Type type = insn(in.b).type;
    Value *value = &use(in.b);
    if (type == vir::Type::I32 || type == vir::Type::I64)
        value = &resize(*value, 8 * access_bytes(type, in.flags), false);
    if (type == vir::Type::Ptr && interface_.pointers_are_words)
        value = &convert(*value, int_type(64), ConversionOp::Ptr2Int);
    const uint64_t align =
        aligned(in.a, uint64_t{1} << vir::insn_align_log2(in.flags));
    effect<IR::Store>(use(in.a), *value, align);
}

/* A volatile or atomic access is an event: a call that both functions must make in the same order with
   the same arguments, and that returns anything.  An atomic operation reads and writes all that others can
   reach.  A volatile load sees what its address holds and changes nothing; a volatile store is an ordinary one
   as well.  Addresses are passed as numbers, since a pass may find out what a loaded one points at. */
Value *Translator::event(const vir::Insn &in, uint32_t v)
{
    const unsigned width = 8u << vir::insn_width_log2(in.flags);
    const bool is_load = in.op == vir::Op::Load;
    const bool is_atomic = !is_load && in.op != vir::Op::Store;
    std::string name = "@vir.";
    name += vir::opcode_info(in.op).name;
    name += "." + std::to_string(in.flags & 15u);
    if (in.flags & vir::VirInsnFlagVol)
        name += ".volatile";
    std::vector<std::pair<Value *, ParamAttrs>> arguments;
    const auto argument_add = [&](Value &value) {
        Value *number = &value;
        if (value.getType().isPtrType())
            number = &convert(value, int_type(64), ConversionOp::Ptr2Int);
        else if (value.getType().isIntType())
            number = &resize(value, width, false);
        arguments.emplace_back(number, ParamAttrs());
    };
    if (is_atomic && in.op != vir::Op::Afence)
        assume_aligned(in.a, uint64_t{1} << vir::insn_align_log2(in.flags));
    const std::array operands{in.a, in.b, in.c};
    const auto &kinds = vir::opcode_info(in.op).operand_kinds;
    for (size_t k = 0; k < operands.size(); k++) {
        if (vir::operand_kind_is_value(kinds[k]))
            argument_add(use(operands[k]));
    }
    if (is_load)
        argument_add(load(in));
    const bool is_pointer = in.type == vir::Type::Ptr;
    const bool is_integer =
        in.type == vir::Type::I32 || in.type == vir::Type::I64;
    IR::Type *type = &type_of(in.type);
    if (is_pointer || is_integer)
        type = &int_type(width);
    Value &result =
        call(*type, std::move(name), event_attributes(is_atomic), arguments);
    if (in.op == vir::Op::Store)
        store(in);
    if (in.type == vir::Type::Void)
        return nullptr;
    if (is_pointer)
        return &convert(result, pointer_type(), ConversionOp::Int2Ptr);
    if (!is_integer)
        return &result;
    const bool is_signed = is_load && (in.flags & vir::VirInsnFlagMs);
    values_[v] = &resize(result, type_of(in.type).bits(), is_signed);
    return values_[v];
}

/* ---- calls ---- */

std::string_view callee_name(const vir::Function &f, const vir::Unit &u,
                             const vir::Insn &call)
{
    const vir::Insn &callee = f.insns[call.a];
    if (callee.op != vir::Op::Symaddr)
        return "";
    return u.symbols[callee.a].name;
}

/* Operand `at` of a call's list.  An integer register's argument is an i64 or a ptr, the same 64 bits (9.1),
   and a pass may change which: where either function passes a pointer both do.  The number of a slot's
   address differs between the two functions; Alive2 compares the pointers by the slot they point into. */
Value &Translator::argument(const vir::Insn &call, uint32_t at)
{
    const uint32_t v = f_.extra[call.c + 1 + at];
    if (!interface_.pointer_arguments.contains(
            {std::string(callee_name(f_, u_, call)), at}))
        return use(v);
    const vir::Insn &in = insn(v);
    if (in.op == vir::Op::P2i && !interface_.pointers_are_words)
        return use(in.a);
    if (in.type == vir::Type::Ptr && !interface_.pointers_are_words)
        return use(v);
    if (in.type == vir::Type::Ptr)
        return convert(convert(use(v), int_type(64), ConversionOp::Ptr2Int),
                       pointer_type(), ConversionOp::Int2Ptr);
    return convert(resize(use(v), 64, false), pointer_type(),
                   ConversionOp::Int2Ptr);
}

/* The C library's functions that the passes know (simplify makes an instruction of a memcpy of a known size,
   counts a literal's strlen): as what they do.  Null for any other callee. */
Value *Translator::library_call(const vir::Insn &in)
{
    const vir::Insn &callee = insn(in.a);
    const uint32_t count = f_.extra[in.c];
    if (callee.op != vir::Op::Symaddr || constant_bits(callee) || count > 3)
        return nullptr;
    const std::string_view name = u_.symbols[callee.a].name;
    const bool copies = name == "memcpy" || name == "memmove";
    const bool known = copies || name == "memset" || name == "memcmp";
    if (!(known && count == 3) && !(name == "strlen" && count == 1))
        return nullptr;
    const auto pointer = [&](uint32_t k) -> Value & {
        const uint32_t operand = f_.extra[in.c + 1 + k];
        if (insn(operand).op == vir::Op::P2i)
            return use(insn(operand).a);
        return convert(use(operand), pointer_type(), ConversionOp::Int2Ptr);
    };
    const auto result = [&](Value &address) -> Value * {
        if (in.type == vir::Type::I64)
            return &convert(address, int_type(64), ConversionOp::Ptr2Int);
        return &address;
    };
    Value &first = pointer(0);
    if (count == 1)
        return &resize(
            make<IR::Strlen>(int_type(64), first, IR::TailCallInfo()),
            type_of(in.type).bits(), false);
    Value &size = use(f_.extra[in.c + 3]);
    if (copies) {
        effect<IR::Memcpy>(first, pointer(1), size, uint64_t{1}, uint64_t{1},
                           name == "memmove", IR::TailCallInfo());
        return result(first);
    }
    if (name == "memset") {
        Value &byte = resize(use(f_.extra[in.c + 2]), 8, false);
        effect<IR::Memset>(first, byte, size, uint64_t{1}, IR::TailCallInfo());
        return result(first);
    }
    return &resize(make<IR::Memcmp>(int_type(32), first, pointer(1), size,
                                    false, IR::TailCallInfo()),
                   type_of(in.type).bits(), false);
}

void Translator::function_call(const vir::Insn &in, uint32_t v)
{
    if (Value *result = library_call(in)) {
        if (in.type != vir::Type::Void)
            values_[v] = result;
        return;
    }
    const uint32_t header = f_.extra[in.b];
    const Group result = signature_group(f_, in.b, vir::GROUP_RESULT);
    std::vector<std::pair<Value *, ParamAttrs>> arguments;
    uint32_t at = in.c + 1;
    if (vir::group_kind(result.word0) == vir::VirGroupSret)
        arguments.emplace_back(&use(f_.extra[at++]), ParamAttrs());
    for (uint32_t g = 0; g < vir::signature_group_count(header); g++) {
        const Group group = signature_group(f_, in.b, g);
        if (vir::group_kind(group.word0) == vir::VirGroupMem) {
            /* the callee gets a copy: what it holds is the argument */
            const uint32_t size = vir::group_size(group.word1);
            if (size > 128)
                throw Unsupported("large argument in memory");
            if (size) {
                IR::Type &bytes = vector_type(size, int_type(8));
                Value &read =
                    make<IR::Load>(bytes, use(f_.extra[at]), uint64_t{1});
                arguments.emplace_back(&make<IR::Freeze>(bytes, read),
                                       ParamAttrs());
            }
            at++;
            continue;
        }
        if (is_word(group)) {
            arguments.emplace_back(&resize(use(f_.extra[at++]), 32, false),
                                   ParamAttrs());
            continue;
        }
        for (uint32_t p = 0; p < vir::group_piece_count(group.word0); p++)
            arguments.emplace_back(&argument(in, at++ - in.c - 1),
                                   ParamAttrs());
    }

    std::vector<IR::Type *> members;
    IR::Type *type = &IR::Type::voidTy;
    if (in.type == vir::Type::Multi) {
        const uint32_t pieces = vir::group_piece_count(result.word0);
        for (uint32_t p = 0; p < pieces; p++)
            members.push_back(
                &type_of(type_of_class(vir::group_class(result.word0, p))));
        for (uint32_t k = v + 1; k < f_.insn_count; k++) {
            if (insn(k).op == vir::Op::Proj && insn(k).a == v)
                members[insn(k).b] = &type_of(insn(k).type);
        }
        type = &struct_type(members);
    } else {
        type = &type_of(in.type);
    }

    FnAttrs attributes;
    attributes.mem.setFullAccess();
    if (in.flags & vir::VirInsnFlagCallPure)
        attributes.mem.setCanOnlyRead();
    if (in.flags & vir::VirInsnFlagCallConst)
        attributes.mem.setNoAccess();
    if (in.flags & (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst)) {
        attributes.set(FnAttrs::WillReturn);
        attributes.set(FnAttrs::NoThrow);
    }
    if (in.flags & vir::VirInsnFlagCallNoreturn)
        attributes.set(FnAttrs::NoReturn);
    const vir::Insn &callee = insn(in.a);
    std::string name;
    Value *pointer = nullptr;
    if (callee.op == vir::Op::Symaddr && !constant_bits(callee))
        name = std::string("@") + u_.symbols[callee.a].name;
    else
        pointer = &use(in.a);
    Value &made = call(*type, std::move(name), attributes, arguments, pointer);
    if (members.empty()) {
        values_[v] = &exposed(made, in);
        return;
    }
    for (uint32_t p = 0; p < members.size(); p++) {
        auto piece =
            std::make_unique<IR::ExtractValue>(*members[p], fresh(), made);
        piece->addIdx(p);
        pieces_[{v, p}] = piece.get();
        block_->addInstr(std::move(piece));
    }
}

/* an operation the spec leaves to the target */
Value &Translator::opaque(const vir::Insn &in)
{
    const vir::OpcodeInfo &info = vir::opcode_info(in.op);
    if (!info.name || info.effects != vir::VirEffectP ||
        in.type == vir::Type::Multi || in.type == vir::Type::Void)
        throw Unsupported(info.name);
    std::string name =
        std::string("@vir.") + info.name + "." + std::to_string(in.flags);
    std::vector<std::pair<Value *, ParamAttrs>> arguments;
    const std::array operands{in.a, in.b, in.c};
    for (uint32_t k = 0; k < 3; k++) {
        const uint32_t kind = info.operand_kinds[k];
        if (kind == vir::VirOperandKindImm)
            name += "." + std::to_string(operands[k]);
        else if (kind == vir::VirOperandKindNone || !operands[k])
            continue; /* (a unary x86 instruction's b) */
        else if (vir::operand_kind_is_value(kind))
            arguments.emplace_back(&use(operands[k]), ParamAttrs());
        else
            throw Unsupported(info.name);
    }
    Value &result =
        call(type_of(in.type), std::move(name), pure_attributes(), arguments);
    static_cast<IR::FnCall &>(result).setApproximated(true);
    return result;
}

/* ---- instructions ---- */

/* The divisor 0 is undefined, but the minimum by -1 is the minimum, remainder 0 (7.3), where Alive2 has
   undefined behaviour: that one is the division by 1. */
Value &Translator::division(const vir::Insn &in, BinOp::Op op)
{
    Value &a = use(in.a);
    Value *b = &use(in.b);
    if ((op == BinOp::SDiv || op == BinOp::SRem) &&
        !vir::type_is_vector(in.type)) {
        const unsigned bits = a.bits();
        const vir::Insn &divisor = insn(in.b);
        const bool known =
            divisor.op == vir::Op::Iconst && divisor.b != 0xffffffffu;
        if (!known) {
            Value &smallest =
                integer(a.getType(),
                        static_cast<uint64_t>(-(int64_t{1} << (bits - 1))));
            Value &overflows = binary(
                BinOp::And, compare(IR::ICmp::EQ, a, smallest),
                compare(IR::ICmp::EQ, *b, integer(a.getType(), ~uint64_t{0})));
            b = &select(overflows, integer(a.getType(), 1), *b);
        }
    }
    unsigned flags = 0;
    if (in.flags & vir::VirInsnFlagExact)
        flags = BinOp::Exact;
    return binary(op, a, *b, flags);
}

/* an operation of vectors (7.5); null for any other */
Value *Translator::vector_translate(const vir::Insn &in)
{
    /* the same bits as integer lanes of `bits` bits */
    const auto as_lanes = [&](Value &v, unsigned bits) -> Value & {
        return convert(v, vector_type(v.bits() / bits, int_type(bits)),
                       ConversionOp::BitCast);
    };
    const auto lane_index = [&](uint32_t lane) -> Value & {
        return integer(int_type(32), lane);
    };
    switch (in.op) {
    case vir::Op::Vsplat: {
        const Lanes lanes = lanes_of(in.type);
        Value *lane = &use(in.a);
        if (!lanes.is_float)
            lane = &resize(*lane, lanes.bits, false);
        return &splat(type_of(in.type), *lane);
    }
    case vir::Op::Vseries: {
        const Lanes lanes = lanes_of(in.type);
        std::vector<Value *> members;
        for (unsigned k = 0; k < lanes.count; k++)
            members.push_back(&integer(lane_type(lanes), k));
        return &aggregate(type_of(in.type), std::move(members));
    }
    case vir::Op::Vicmp:
        return &convert(compare(integer_condition(in), use(in.a), use(in.b)),
                        type_of(in.type), ConversionOp::SExt);
    case vir::Op::Vfcmp:
        return &convert(float_compare(in.flags, use(in.a), use(in.b)),
                        type_of(in.type), ConversionOp::SExt);
    case vir::Op::Vbitsel: {
        Value &mask = as_lanes(use(in.a), 64);
        Value &ones =
            splat(mask.getType(), integer(int_type(64), ~uint64_t{0}));
        Value &taken = binary(BinOp::And, mask, as_lanes(use(in.b), 64));
        Value &other = binary(BinOp::And, binary(BinOp::Xor, mask, ones),
                              as_lanes(use(in.c), 64));
        return &convert(binary(BinOp::Or, taken, other), type_of(in.type),
                        ConversionOp::BitCast);
    }
    case vir::Op::Vs2f:
        return &make<IR::FpConversionOp>(
            type_of(in.type), use(in.a), IR::FpConversionOp::SIntToFP,
            IR::FpRoundingMode(), IR::FpExceptionMode(), 0u,
            IR::FastMathFlags());
    case vir::Op::Vrev: {
        Value &a = use(in.a);
        std::vector<unsigned> choice;
        for (unsigned k = lanes_of(in.type).count; k-- > 0;)
            choice.push_back(k);
        return &make<IR::ShuffleVector>(a.getType(), a, a, choice);
    }
    case vir::Op::Vreduce:
        return &make<IR::UnaryReductionOp>(type_of(in.type), use(in.a),
                                           IR::UnaryReductionOp::Add);
    case vir::Op::Vinsert: {
        Value *lane = &use(in.b);
        const Lanes lanes = lanes_of(in.type);
        if (!lanes.is_float)
            lane = &resize(*lane, lanes.bits, false);
        return &make<IR::InsertElement>(type_of(in.type), use(in.a), *lane,
                                        lane_index(in.c));
    }
    case vir::Op::Vextract: {
        Value &a = use(in.a);
        IR::Type &lane = lane_type(lanes_of(insn(in.a).type));
        Value &read = make<IR::ExtractElement>(lane, a, lane_index(in.b));
        if (lane.isIntType())
            return &resize(read, type_of(in.type).bits(), false);
        return &read;
    }
    case vir::Op::Vconst: {
        std::vector<Value *> words;
        const unsigned count = type_of(in.type).bits() / 32;
        for (unsigned k = 0; k < count; k++)
            words.push_back(&integer(
                int_type(32), static_cast<uint64_t>(int64_t{
                                  static_cast<int32_t>(f_.extra[in.a + k])})));
        Value &list =
            aggregate(vector_type(count, int_type(32)), std::move(words));
        return &convert(list, type_of(in.type), ConversionOp::BitCast);
    }
    case vir::Op::Vshuffle: {
        std::vector<unsigned> choice;
        std::vector<Value *> kept;
        for (unsigned k = 0; k < 16; k++) {
            unsigned from = f_.extra[in.c + k / 4] >> (8 * (k % 4)) & 0xff;
            uint64_t keep = ~uint64_t{0};
            if (from > 31) {
                from = 0;
                keep = 0;
            }
            choice.push_back(from);
            kept.push_back(&integer(int_type(8), keep));
        }
        IR::Type &type = vector_type(16, int_type(8));
        Value &moved = make<IR::ShuffleVector>(type, as_lanes(use(in.a), 8),
                                               as_lanes(use(in.b), 8), choice);
        Value &masked =
            binary(BinOp::And, moved, aggregate(type, std::move(kept)));
        return &convert(masked, type_of(in.type), ConversionOp::BitCast);
    }
    case vir::Op::Vwiden: /* f64's 8 bytes, zero-extended */
        return &convert(as_lanes(use(in.a), 8), type_of(in.type),
                        ConversionOp::ZExt);
    case vir::Op::Vnarrow: { /* signed lanes, clamped to a byte */
        Value &lanes = use(in.a);
        IR::Type &type = lanes.getType();
        Value &bottom = binary(BinOp::SMax, lanes, zero(type));
        Value &clamped = binary(BinOp::SMin, bottom,
                                splat(type, integer(int_type(16), 255)));
        Value &bytes =
            convert(clamped, vector_type(8, int_type(8)), ConversionOp::Trunc);
        return &convert(bytes, type_of(in.type), ConversionOp::BitCast);
    }
    case vir::Op::Vjoin: {
        Value &low = as_lanes(use(in.a), 64);
        Value &high = as_lanes(use(in.b), 64);
        std::vector<unsigned> choice;
        for (unsigned k = 0; k < lanes_of(in.type).count; k++)
            choice.push_back(k);
        return &make<IR::ShuffleVector>(type_of(in.type), low, high, choice);
    }
    case vir::Op::Vhalf: {
        Value &whole = as_lanes(use(in.a), 64);
        const unsigned count = whole.bits() / 128;
        std::vector<unsigned> choice;
        for (unsigned k = 0; k < count; k++)
            choice.push_back(in.b * count + k);
        Value &half = make<IR::ShuffleVector>(vector_type(count, int_type(64)),
                                              whole, whole, choice);
        return &convert(half, type_of(in.type), ConversionOp::BitCast);
    }
    default:
        return nullptr;
    }
}

BinOp::Op binary_operation(vir::Op op)
{
    switch (op) {
    case vir::Op::Add:
        return BinOp::Add;
    case vir::Op::Sub:
        return BinOp::Sub;
    case vir::Op::Mul:
        return BinOp::Mul;
    case vir::Op::Sdiv:
        return BinOp::SDiv;
    case vir::Op::Udiv:
        return BinOp::UDiv;
    case vir::Op::Srem:
        return BinOp::SRem;
    case vir::Op::Urem:
        return BinOp::URem;
    case vir::Op::And:
        return BinOp::And;
    case vir::Op::Or:
        return BinOp::Or;
    case vir::Op::Xor:
        return BinOp::Xor;
    case vir::Op::Shl:
        return BinOp::Shl;
    case vir::Op::Lshr:
        return BinOp::LShr;
    case vir::Op::Ashr:
        return BinOp::AShr;
    case vir::Op::Umulhi:
        return BinOp::UMulH;
    case vir::Op::Smulhi:
        return BinOp::SMulH;
    default:
        throw Unsupported("binary operation");
    }
}

/* add's nsw and nuw; VIR's lanes wrap whatever the flags say (7.5.2) */
unsigned wrap_flags(const vir::Insn &in)
{
    unsigned flags = 0;
    if (vir::type_is_vector(in.type))
        return 0;
    if (in.flags & vir::VirInsnFlagNsw)
        flags |= BinOp::NSW;
    if (in.flags & vir::VirInsnFlagNuw)
        flags |= BinOp::NUW;
    return flags;
}

/* A parameter or a call's result is a pointer into any exposed object (6.3), as an `i2p` is: Alive2 would
   hold it to the one object it points at, which is the other way a pair is checked (Reach). */
Value &Translator::exposed(Value &value, const vir::Insn &in)
{
    if (in.type != vir::Type::Ptr || interface_.reach != Reach::Everything)
        return value;
    return convert(convert(value, int_type(64), ConversionOp::Ptr2Int),
                   pointer_type(), ConversionOp::Int2Ptr);
}

/* the sum, which holds pointer's address, as a pointer into its object */
Value &Translator::sum_into(uint32_t pointer, const AddressSum &sum)
{
    Value *bytes = &integer(int_type(64), sum.constant);
    for (const auto &[value, count] : sum.factors) {
        if (value == pointer)
            continue;
        Value &term =
            binary(BinOp::Mul, use(value), integer(int_type(64), count));
        bytes = &binary(BinOp::Add, *bytes, term);
    }
    auto gep = std::make_unique<IR::GEP>(pointer_type(), fresh(), use(pointer),
                                         false, false, false);
    gep->addIdx(1, *bytes);
    Value &result = *gep;
    block_->addInstr(std::move(gep));
    return result;
}

/* The caller extended a narrow one to 32 bits, where the flags say so. */
Value &Translator::parameter(const vir::Insn &in)
{
    Value &value = exposed(*params_.at({in.a, in.b}), in);
    unsigned bits = 0;
    if (in.flags & vir::VirInsnFlagNarrowByte)
        bits = 8;
    else if (in.flags & vir::VirInsnFlagNarrowHalf)
        bits = 16;
    if (bits && value.getType().isIntType()) {
        Value &word = resize(value, 32, false);
        Value &extended = resize(resize(word, bits, false), 32,
                                 (in.flags & vir::VirInsnFlagMs) != 0);
        effect<IR::Assume>(compare(IR::ICmp::EQ, word, extended),
                           IR::Assume::AndNonPoison);
    }
    if (value.getType().isPtrType() && (in.flags & vir::VirInsnFlagNonnull)) {
        IR::Type &word = int_type(64);
        Value &address =
            make<ConversionOp>(word, value, ConversionOp::Ptr2Addr);
        Value &low = binary(
            BinOp::And, address,
            integer(word, (uint64_t{1} << vir::insn_align_log2(in.flags)) - 1));
        effect<IR::Assume>(compare(IR::ICmp::EQ, low, integer(word, 0)),
                           IR::Assume::AndNonPoison);
        effect<IR::Assume>(compare(IR::ICmp::NE, address, integer(word, 0)),
                           IR::Assume::AndNonPoison);
    }
    return value;
}

Value *Translator::value_translate(const vir::Insn &in, uint32_t v)
{
    const bool is_vector = vir::type_is_vector(in.type);
    switch (in.op) {
    case vir::Op::Param:
        return &parameter(in);
    case vir::Op::Proj:
        return &exposed(*pieces_.at({in.a, in.b}), in);
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
        return &binary(binary_operation(in.op), use(in.a), use(in.b),
                       wrap_flags(in));
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Umulhi:
    case vir::Op::Smulhi:
        return &binary(binary_operation(in.op), use(in.a), use(in.b));
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
        return &division(in, binary_operation(in.op));
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        Value &a = use(in.a);
        if (is_vector) {
            const Lanes lanes = lanes_of(in.type);
            if (vir::type_is_vector(insn(in.b).type))
                return &opaque(in);
            return &binary(binary_operation(in.op), a,
                           splat(a.getType(), shift_count(in.b, lanes.bits)));
        }
        unsigned flags = wrap_flags(in);
        if (in.op != vir::Op::Shl) {
            flags = 0;
            if (in.flags & vir::VirInsnFlagExact)
                flags = BinOp::Exact;
        }
        return &binary(binary_operation(in.op), a, shift_count(in.b, a.bits()),
                       flags);
    }
    case vir::Op::Rotl: {
        Value &a = use(in.a);
        return &make<IR::TernaryOp>(a.getType(), a, a,
                                    shift_count(in.b, a.bits()),
                                    IR::TernaryOp::FShl);
    }
    case vir::Op::Neg: {
        Value &a = use(in.a);
        Value *zero = nullptr;
        if (is_vector)
            zero =
                &splat(a.getType(), integer(lane_type(lanes_of(in.type)), 0));
        else
            zero = &integer(a.getType(), 0);
        return &binary(BinOp::Sub, *zero, a, wrap_flags(in));
    }
    case vir::Op::Not: {
        Value &a = use(in.a);
        Value *ones = nullptr;
        if (is_vector)
            ones = &splat(a.getType(),
                          integer(lane_type(lanes_of(in.type)), ~uint64_t{0}));
        else
            ones = &integer(a.getType(), ~uint64_t{0});
        return &binary(BinOp::Xor, a, *ones);
    }
    case vir::Op::Clz:
    case vir::Op::Ctz: {
        Value &a = use(in.a);
        const bool nonzero = in.flags & vir::VirInsnFlagNz;
        BinOp::Op op = BinOp::Cttz;
        if (in.op == vir::Op::Clz)
            op = BinOp::Ctlz;
        Value &result =
            make<BinOp>(a.getType(), a, integer(int_type(1), nonzero), op);
        if (nonzero)
            return &well_defined(result);
        return &result;
    }
    case vir::Op::Popcnt:
        return &make<IR::UnaryOp>(type_of(in.type), use(in.a),
                                  IR::UnaryOp::Ctpop);
    case vir::Op::Bswap:
        return &make<IR::UnaryOp>(type_of(in.type), use(in.a),
                                  IR::UnaryOp::BSwap);
    case vir::Op::Ext: {
        Value &low =
            resize(use(in.a), 8u << vir::insn_width_log2(in.flags), false);
        return &resize(low, type_of(in.type).bits(),
                       in.flags & vir::VirInsnFlagMs);
    }
    case vir::Op::Trunc:
        return &resize(use(in.a), 32, false);
    case vir::Op::Icmp:
        return &boolean(compare(integer_condition(in), use(in.a), use(in.b)));
    case vir::Op::Fcmp:
        return &boolean(float_compare(in.flags, use(in.a), use(in.b)));
    case vir::Op::Select:
        return &select(truth(in.a), use(in.b), use(in.c));
    case vir::Op::Fadd:
        return &float_binary(IR::FpBinOp::FAdd, use(in.a), use(in.b));
    case vir::Op::Fsub:
        return &float_binary(IR::FpBinOp::FSub, use(in.a), use(in.b));
    case vir::Op::Fmul:
        return &float_binary(IR::FpBinOp::FMul, use(in.a), use(in.b));
    case vir::Op::Fdiv:
        return &float_binary(IR::FpBinOp::FDiv, use(in.a), use(in.b));
    case vir::Op::Fmin:
    case vir::Op::Fmax: {
        uint32_t code = 2; /* olt */
        if (in.op == vir::Op::Fmax)
            code = 4; /* ogt */
        Value &a = use(in.a);
        Value &b = use(in.b);
        /* (which of two zeros is not told apart) */
        if (in.flags & vir::VirInsnFlagNumber)
            return &select(float_compare(6, a, a), b,
                           select(float_compare(code, b, a), b, a));
        return &select(float_compare(code, a, b), a, b);
    }
    case vir::Op::Fma: {
        Value *a = &use(in.a);
        Value *c = &use(in.c);
        if (in.flags & vir::VirInsnFlagNegp)
            a = &float_unary(IR::FpUnaryOp::FNeg, *a);
        if (in.flags & vir::VirInsnFlagNegc)
            c = &float_unary(IR::FpUnaryOp::FNeg, *c);
        return &make<IR::FpTernaryOp>(
            type_of(in.type), *a, use(in.b), *c, IR::FpTernaryOp::FMA,
            IR::FastMathFlags(), IR::FpRoundingMode(), IR::FpExceptionMode());
    }
    case vir::Op::Fneg:
        return &float_unary(IR::FpUnaryOp::FNeg, use(in.a));
    case vir::Op::Fabs:
        return &float_unary(IR::FpUnaryOp::FAbs, use(in.a));
    case vir::Op::Fsqrt:
        return &float_unary(IR::FpUnaryOp::Sqrt, use(in.a));
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
    case vir::Op::S2f:
    case vir::Op::U2f:
    case vir::Op::F2s:
    case vir::Op::F2u: {
        IR::FpConversionOp::Op op = IR::FpConversionOp::FPExt;
        if (in.op == vir::Op::Ftrunc)
            op = IR::FpConversionOp::FPTrunc;
        else if (in.op == vir::Op::S2f)
            op = IR::FpConversionOp::SIntToFP;
        else if (in.op == vir::Op::U2f)
            op = IR::FpConversionOp::UIntToFP;
        else if (in.op == vir::Op::F2s)
            op = IR::FpConversionOp::FPToSInt;
        else if (in.op == vir::Op::F2u)
            op = IR::FpConversionOp::FPToUInt;
        Value &result = make<IR::FpConversionOp>(
            type_of(in.type), use(in.a), op, IR::FpRoundingMode(),
            IR::FpExceptionMode(), 0u, IR::FastMathFlags());
        if (in.op == vir::Op::F2s || in.op == vir::Op::F2u)
            return &well_defined(result);
        return &result;
    }
    case vir::Op::Bitcast:
        return &convert(use(in.a), type_of(in.type), ConversionOp::BitCast);
    case vir::Op::Ptradd: {
        Value &pointer = use(in.a);
        auto gep = std::make_unique<IR::GEP>(pointer_type(), fresh(), pointer,
                                             false, false, false);
        gep->addIdx(1, use(in.b));
        Value *result = gep.get();
        block_->addInstr(std::move(gep));
        return result;
    }
    case vir::Op::Psub:
        return &binary(
            BinOp::Sub,
            make<ConversionOp>(int_type(64), use(in.a), ConversionOp::Ptr2Addr),
            make<ConversionOp>(int_type(64), use(in.b),
                               ConversionOp::Ptr2Addr));
    case vir::Op::P2i:
        return &make<ConversionOp>(int_type(64), use(in.a),
                                   ConversionOp::Ptr2Int);
    case vir::Op::I2p:
        if (const uint32_t pointer = folded_round_trip(in))
            return &use(pointer);
        if (const uint32_t pointer = summed_pointer(f_, in);
            pointer && interface_.reach == Reach::NumbersHeld)
            return &sum_into(pointer, address_sum(f_, in.a, 8));
        return &make<ConversionOp>(pointer_type(), use(in.a),
                                   ConversionOp::Int2Ptr);
    case vir::Op::Load:
        if (in.flags & vir::VirInsnFlagVol)
            return event(in, v);
        return &load(in);
    case vir::Op::Umulwide: {
        Value &a = use(in.a);
        Value &b = use(in.b);
        pieces_[{v, 0}] = &binary(BinOp::Mul, a, b);
        pieces_[{v, 1}] = &binary(BinOp::UMulH, a, b);
        return nullptr;
    }
    case vir::Op::Aload:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
        return event(in, v);
    default:
        if (Value *result = vector_translate(in))
            return result;
        return &opaque(in);
    }
}

/* ---- control flow ---- */

void Translator::unreachable()
{
    effect<IR::Assume>(integer(int_type(1), 0), IR::Assume::AndNonPoison);
}

void Translator::branch(const vir::Insn &in)
{
    const vir::Block &target = f_.blocks[in.a];
    for (uint32_t k = 0; k < target.parameter_count; k++) {
        Value &argument = use(f_.extra[in.c + k]);
        auto *phi = static_cast<IR::Phi *>(values_[target.first + k]);
        phi->addValue(argument, std::string(block_->getName()));
    }
    effect<IR::Branch>(block(in.a));
}

/* a chain of range tests, one block each: the targets have no parameters (8.2) */
void Translator::switch_translate(const vir::Insn &in, uint32_t from)
{
    Value &selector = use(in.a);
    const uint32_t count = vir::switch_count(&f_, &in);
    if (count > 64)
        throw Unsupported("switch of more than 64 cases");
    for (uint32_t k = 0; k < count; k++) {
        const vir::SwitchCase entry = vir::switch_case_get(&f_, &in, k);
        IR::Type &type = selector.getType();
        Value *hit = nullptr;
        if (entry.lo == entry.hi) {
            hit = &compare(IR::ICmp::EQ, selector, integer(type, entry.lo));
        } else {
            Value &index =
                binary(BinOp::Sub, selector, integer(type, entry.lo));
            hit = &compare(IR::ICmp::ULE, index,
                           integer(type, entry.hi - entry.lo));
        }
        IR::BasicBlock &next =
            out_.getBB(block_name(from) + ".case" + std::to_string(k + 1));
        effect<IR::Branch>(*hit, block(entry.block), next);
        block_ = &next;
    }
    effect<IR::Branch>(block(in.b));
}

void Translator::ret(const vir::Insn &in)
{
    /* nobody reads a slot after the return: whatever is left in one is the same */
    for (const auto &[id, slot] : shared_slots_)
        effect<IR::Memset>(*slot, integer(int_type(8), 0),
                           integer(int_type(64), interface_.slots.at(id).size),
                           uint64_t{1}, IR::TailCallInfo());
    const uint32_t count = f_.extra[in.c];
    if (!count) {
        effect<IR::Return>(IR::Type::voidTy, Value::voidVal);
        return;
    }
    if (count != interface_.results.size())
        throw Unsupported("result pieces");
    std::vector<Value *> members;
    for (uint32_t k = 0; k < count; k++)
        members.push_back(&use(f_.extra[in.c + 1 + k]));
    if (count == 1) {
        if (interface_.result_bits)
            members[0] = &resize(*members[0], interface_.result_bits, false);
        effect<IR::Return>(members[0]->getType(), *members[0]);
        return;
    }
    auto &type = const_cast<IR::Type &>(out_.getType());
    effect<IR::Return>(type, aggregate(type, std::move(members)));
}

void Translator::insn_translate(uint32_t v)
{
    const vir::Insn &in = insn(v);
    switch (in.op) {
    case vir::Op::Store:
        if (in.flags & vir::VirInsnFlagVol)
            event(in, v);
        else
            store(in);
        return;
    case vir::Op::Astore:
    case vir::Op::Afence:
        event(in, v);
        return;
    case vir::Op::Barrier: {
        FnAttrs attributes;
        attributes.mem.setFullAccess();
        attributes.set(FnAttrs::NoThrow);
        attributes.set(FnAttrs::NoFree);
        call(IR::Type::voidTy, "@vir.barrier." + std::to_string(in.flags),
             attributes, {});
        return;
    }
    case vir::Op::Memcpy:
        /* (Alive2's has no volatile bit, and one it does not see could be dropped) */
        if (vir::is_volatile(in))
            throw Unsupported("volatile memcpy");
        effect<IR::Memcpy>(
            use(in.a), use(in.b), use(in.c),
            aligned(in.a, uint64_t{1} << vir::insn_align_log2(in.flags)),
            aligned(in.b, uint64_t{1} << vir::insn_source_align_log2(in.flags)),
            false, IR::TailCallInfo());
        return;
    case vir::Op::Memset:
        effect<IR::Memset>(
            use(in.a), resize(use(in.b), 8, false), use(in.c),
            aligned(in.a, uint64_t{1} << vir::insn_align_log2(in.flags)),
            IR::TailCallInfo());
        return;
    case vir::Op::Call:
        function_call(in, v);
        return;
    default:
        values_[v] = value_translate(in, v);
        return;
    }
}

IR::Function Translator::run()
{
    if (f_.flags & vir::VirFunctionFlagFenv)
        throw Unsupported("fenv");
    if (f_.flags & vir::VirFunctionFlagEh)
        throw Unsupported("exceptions");
    out_ = IR::Function(IR::Type::voidTy,
                        std::string("@") + u_.symbols[f_.symbol].name);
    if (!(f_.flags & vir::VirFunctionFlagNullinvalid))
        out_.getFnAttrs().set(FnAttrs::NullPointerIsValid);
    /* (none by default, which makes every access undefined) */
    out_.getFnAttrs().mem.setFullAccess();
    interface_make();

    /* the blocks in VIR's order (after their dominators, C2), with their parameters */
    unsigned number = 0;
    std::vector<std::string> names(f_.insn_count);
    for (uint32_t b = 0; b < f_.block_count; b++) {
        const vir::Block &from = f_.blocks[b];
        IR::BasicBlock &to = block(b);
        for (uint32_t k = 0; k < from.insn_count; k++) {
            const uint32_t v = from.first + k;
            /* (the numbers the text form gives, SPEC-vir.md 11.6) */
            names[v] = "%" + block_name(b) + "_" + std::to_string(k);
            if (insn(v).type != vir::Type::Void)
                names[v] = "%v" + std::to_string(number++);
            if (k >= from.parameter_count)
                continue;
            auto phi = std::make_unique<IR::Phi>(type_of(insn(v).type),
                                                 std::string(names[v]));
            values_[v] = phi.get();
            to.addInstr(std::move(phi));
        }
    }
    for (uint32_t b = 0; b < f_.block_count; b++) {
        const vir::Block &from = f_.blocks[b];
        block_ = &block(b);
        if (b == 0)
            slots_make();
        const uint32_t last = from.first + from.insn_count - 1;
        for (uint32_t v = from.first + from.parameter_count; v <= last; v++) {
            const vir::Insn &in = insn(v);
            value_name_ = names[v];
            temporary_ = 0;
            switch (in.op) {
            case vir::Op::Br:
                branch(in);
                break;
            case vir::Op::Brif:
                effect<IR::Branch>(truth(in.a), block(in.b), block(in.c));
                break;
            case vir::Op::Switch:
                switch_translate(in, b);
                break;
            case vir::Op::Ret:
                ret(in);
                break;
            case vir::Op::Trap: {
                if (in.flags & vir::VirInsnFlagUnreachable) {
                    unreachable();
                    break;
                }
                FnAttrs attributes;
                attributes.set(FnAttrs::NoReturn);
                attributes.set(FnAttrs::NoThrow);
                call(IR::Type::voidTy, "#trap", attributes, {});
                unreachable();
                break;
            }
            default:
                insn_translate(v);
                break;
            }
        }
    }
    return std::move(out_);
}

} // namespace

/* ---- what the two functions of a pair have in common ---- */

bool is_library_call(const vir::Function &f, const vir::Unit &u,
                     const vir::Insn &in)
{
    const std::string_view name = callee_name(f, u, in);
    return (f.extra[in.c] == 3 && (name == "memcpy" || name == "memmove" ||
                                   name == "memset" || name == "memcmp")) ||
           (f.extra[in.c] == 1 && name == "strlen");
}

/* The slots and the arguments in memory, which are the function's own as a slot is, and which of them others
   can reach (6.4): used as more than the address of an access. */
void Interface::slots_add(const vir::Function &f,
                          const std::vector<uint32_t> &ids)
{
    for (uint32_t s = 0; s < f.slot_count; s++) {
        const vir::Slot &slot = f.slot[s];
        const auto [at, added] = slots.try_emplace(
            id_of(ids, s), SharedSlot{.size = slot.size, .align = slot.align});
        if (!added &&
            (at->second.size != slot.size || at->second.align != slot.align))
            at->second.differs = true;
        for (uint32_t other = 0; other < s; other++) {
            const vir::Slot &with = f.slot[other];
            if (slot.hint == INT64_MIN || with.hint == INT64_MIN)
                continue;
            if (slot.hint < with.hint + static_cast<int64_t>(with.size) &&
                with.hint < slot.hint + static_cast<int64_t>(slot.size))
                has_overlaid_slots = true;
        }
    }
    const uint32_t header = f.extra[f.signature];
    for (uint32_t g = 0; g < vir::signature_group_count(header); g++) {
        const Group group = signature_group(f, f.signature, g);
        if (vir::group_kind(group.word0) == vir::VirGroupMem)
            slots.try_emplace(
                memory_parameter_id(g),
                SharedSlot{.size = vir::group_size(group.word1),
                           .align = std::max(
                               1u << vir::group_align_log2(group.word1), 8u)});
    }
    constexpr uint32_t none = UINT32_MAX;
    std::vector<uint32_t> based(f.insn_count, none); /* a slot's id */
    for (uint32_t v = 1; v < f.insn_count; v++) {
        const vir::Insn &in = f.insns[v];
        if (v < f.constant_count) {
            if (in.op == vir::Op::Slotaddr)
                based[v] = id_of(ids, in.a);
            continue;
        }
        if (in.op == vir::Op::Ptradd)
            based[v] = based[in.a];
        if (in.op == vir::Op::Param &&
            slots.contains(memory_parameter_id(in.a)))
            based[v] = memory_parameter_id(in.a);
        const bool is_volatile = in.flags & vir::VirInsnFlagVol;
        vir::OperandIterator operands =
            vir::operand_iterator(const_cast<vir::Function *>(&f),
                                  const_cast<vir::Insn *>(&in), false);
        while (const uint32_t *operand =
                   vir::operand_iterator_next(&operands)) {
            if (based[*operand] == none)
                continue;
            bool is_private =
                in.op == vir::Op::Psub || in.op == vir::Op::Icmp ||
                in.op == vir::Op::Memcpy || in.op == vir::Op::Memset;
            if (operand == &in.a &&
                (in.op == vir::Op::Ptradd ||
                 ((in.op == vir::Op::Load || in.op == vir::Op::Store) &&
                  !is_volatile)))
                is_private = true;
            if (!is_private)
                slots.at(based[*operand]).is_exposed = true;
        }
    }
}

/* What every execution claims of a symbol's alignment before anything that may not return. */
uint32_t sure_alignment(const vir::Function &f, uint32_t symbol)
{
    uint32_t align = 1;
    const vir::Block &entry = f.blocks[0];
    for (uint32_t v = entry.first; v < entry.first + entry.insn_count; v++) {
        const vir::Insn &in = f.insns[v];
        if (in.op == vir::Op::Param || in.op == vir::Op::Ptradd)
            continue;
        if (vir::opcode_info(in.op).effects == vir::VirEffectP)
            continue;
        if ((in.op != vir::Op::Load && in.op != vir::Op::Store) ||
            (in.flags & vir::VirInsnFlagVol))
            break;
        const vir::Insn &address = f.insns[in.a];
        const uint32_t claim = 1u << vir::insn_align_log2(in.flags);
        if (address.op == vir::Op::Symaddr && address.a == symbol &&
            constant_bits(address) % claim == 0)
            align = std::max(align, claim);
    }
    return align;
}

/* How much of the one integer returned the caller may read. */
unsigned bits_returned(const vir::Function &f, const vir::Insn &in)
{
    if (in.flags & vir::VirInsnFlagNarrowByte)
        return 8;
    if (in.flags & vir::VirInsnFlagNarrowHalf)
        return 16;
    if (is_word(signature_group(f, f.signature, vir::GROUP_RESULT)))
        return 32;
    return 64;
}

/* p == 0 and p != 0 */
bool is_null_test(const vir::Function &f, const vir::Insn &in)
{
    const vir::Insn &with = f.insns[in.b];
    return (in.flags & 15u) < 2 && with.op == vir::Op::Iconst &&
           !constant_bits(with);
}

/* An address as an expression of the function's inputs, the same text in both functions of a pair for the
   same expression; what is not an address or a constant is "?". */
std::string address_text(const vir::Function &f, const vir::Unit &u,
                         const std::vector<uint32_t> &ids, uint32_t v)
{
    std::string text;
    while (f.insns[v].op == vir::Op::Ptradd) {
        const vir::Insn &step = f.insns[f.insns[v].b];
        if (step.op == vir::Op::Iconst)
            text += "+" + std::to_string(constant_bits(step));
        else
            text += "+?";
        v = f.insns[v].a;
    }
    const vir::Insn &root = f.insns[v];
    if (root.op == vir::Op::Slotaddr)
        return text + "$" + std::to_string(Interface::id_of(ids, root.a)) +
               "+" + std::to_string(constant_bits(root));
    if (root.op == vir::Op::Symaddr)
        return text + "@" + u.symbols[root.a].name + "+" +
               std::to_string(constant_bits(root));
    if (root.op == vir::Op::Param)
        return text + "p" + std::to_string(root.a) + "." +
               std::to_string(root.b);
    return text + "?";
}

/* A tag of the target is the source's where every such access of the source has that tag: those of this
   operation, type and width, or those of them at this address. */
void Interface::tag_add(const vir::Function &f, const vir::Unit &u,
                        const std::vector<uint32_t> &ids, const vir::Insn &in,
                        bool is_source)
{
    uint32_t tag = in.b;
    vir::Type type = in.type;
    if (in.op == vir::Op::Store) {
        tag = in.c;
        type = f.insns[in.b].type;
    }
    const std::tuple any{in.op, type, in.flags & 3u, std::string()};
    const std::tuple here{in.op, type, in.flags & 3u,
                          address_text(f, u, ids, in.a)};
    if (is_source) {
        source_tags[any].insert(tag);
        source_tags[here].insert(tag);
        return;
    }
    const std::set<uint32_t> only{tag};
    /* (an address that is not all known, "?", may be another one) */
    const bool is_known = std::get<3>(here).find('?') == std::string::npos;
    if (tag && source_tags[any] != only &&
        !(is_known && source_tags[here] == only))
        has_new_tag = true;
}

void Interface::add(const vir::Function &f, const vir::Unit &u,
                    const std::vector<uint32_t> &slot_ids, bool is_source)
{
    slots_add(f, slot_ids);
    std::vector<bool> is_callee(u.symbols.size(), false);
    std::vector<bool> is_used(u.symbols.size(), false);
    for (uint32_t v = f.constant_count; v < f.insn_count; v++) {
        const vir::Insn &in = f.insns[v];
        vir::OperandIterator operands =
            vir::operand_iterator(const_cast<vir::Function *>(&f),
                                  const_cast<vir::Insn *>(&in), false);
        while (const uint32_t *operand =
                   vir::operand_iterator_next(&operands)) {
            const vir::Insn &value = f.insns[*operand];
            if (value.op != vir::Op::Symaddr)
                continue;
            const bool direct = operand == &in.a && in.op == vir::Op::Call &&
                                !constant_bits(value);
            if (direct)
                is_callee[value.a] = true;
            else
                is_used[value.a] = true;
        }
        if (in.op == vir::Op::I2p) {
            has_i2p = true;
            if (summed_pointer(f, in))
                has_summed_pointer = true;
            if (round_trip(f, in) && is_source)
                source_round_trips++;
            else if (round_trip(f, in))
                target_round_trips++;
        }
        if (in.type == vir::Type::Ptr &&
            (in.op == vir::Op::Param || in.op == vir::Op::Proj))
            has_outside_pointer = true;
        if (in.op == vir::Op::P2i || in.op == vir::Op::Psub ||
            (in.op == vir::Op::Icmp && f.insns[in.a].type == vir::Type::Ptr &&
             !is_null_test(f, in)))
            has_address_as_number = true;
        const bool is_access =
            in.op == vir::Op::Load || in.op == vir::Op::Store;
        if (in.op == vir::Op::Barrier || in.op == vir::Op::Aload ||
            in.op == vir::Op::Astore || in.op == vir::Op::Axchg ||
            in.op == vir::Op::Axadd || in.op == vir::Op::Acas ||
            in.op == vir::Op::Afence ||
            (is_access && (in.flags & vir::VirInsnFlagVol)) ||
            (in.op == vir::Op::Call && !is_library_call(f, u, in)))
            has_events = true;
        /* (whole words are read as one only where each is a word of its own) */
        if (in.op == vir::Op::Call && is_library_call(f, u, in))
            one_width = false;
        if (is_access)
            tag_add(f, u, slot_ids, in, is_source);
        if (in.op == vir::Op::Call) {
            for (uint32_t k = 0; k < f.extra[in.c]; k++) {
                const vir::Insn &value = f.insns[f.extra[in.c + 1 + k]];
                if (value.type == vir::Type::Ptr || value.op == vir::Op::P2i)
                    pointer_arguments.emplace(callee_name(f, u, in), k);
            }
        }
        if (in.op == vir::Op::Store) {
            const vir::Insn *value = &f.insns[in.b];
            if (value->op == vir::Op::P2i)
                value = &f.insns[value->a];
            while (value->op == vir::Op::Ptradd)
                value = &f.insns[value->a];
            if (value->op == vir::Op::Slotaddr || value->op == vir::Op::Symaddr)
                stores_object_address = true;
        }
        if (in.op == vir::Op::Param) {
            const auto [at, added] =
                parameters.try_emplace({in.a, in.b}, in.type);
            if (!added && at->second != in.type)
                throw Unsupported("parameter of two types");
        }
        if (in.op == vir::Op::Ret) {
            std::vector<vir::Type> types;
            for (uint32_t k = 0; k < f.extra[in.c]; k++)
                types.push_back(f.insns[f.extra[in.c + 1 + k]].type);
            if (!has_results)
                results = types;
            else if (results != types)
                throw Unsupported("result of two types");
            has_results = true;
            if (types.size() == 1 && types[0] == vir::Type::I64) {
                unsigned *bits = &target_result_bits;
                if (is_source)
                    bits = &result_bits;
                *bits = std::max(*bits, bits_returned(f, in));
            }
        }
        if (in.op == vir::Op::Memcpy || in.op == vir::Op::Memset)
            one_width = false;
        if (in.op == vir::Op::Load || in.op == vir::Op::Store) {
            vir::Type type = in.type;
            if (in.op == vir::Op::Store)
                type = f.insns[in.b].type;
            const unsigned bytes = access_bytes(type, in.flags);
            if (uint64_t{1} << vir::insn_align_log2(in.flags) < bytes)
                one_width = false;
            if (width && width != bytes)
                one_width = false;
            width = bytes;
            const bool is_store = in.op == vir::Op::Store;
            if (type == vir::Type::Ptr && is_store)
                stores_pointer = true;
            else if (type == vir::Type::Ptr)
                loads_pointer = true;
            else if (bytes >= 8)
                word_access = true;
            else if (is_store)
                stores_parts = true;
            else
                loads_parts = true;
        }
    }
    const bool pointer_access = loads_pointer || stores_pointer;
    pointers_are_words = has_i2p || (pointer_access && word_access);
    for (uint32_t s = 0; s < u.symbols.size(); s++) {
        if (!is_used[s])
            continue;
        const std::string name = u.symbols[s].name;
        GlobalSymbol *known = nullptr;
        for (GlobalSymbol &global : globals) {
            if (global.name == name)
                known = &global;
        }
        if (!known) {
            globals.push_back({.name = name,
                               .is_function = false,
                               .is_literal = name.starts_with(".L.str")});
            known = &globals.back();
        }
        if (is_callee[s])
            known->is_function = true;
        if (is_source)
            known->align = sure_alignment(f, s);
    }
}

uint32_t Interface::id_of(const std::vector<uint32_t> &ids, uint32_t slot)
{
    if (slot >= ids.size())
        throw Unsupported("slots without their ids");
    return ids[slot];
}

/* An exposed slot is outside memory with a name where something happens that Alive2 does not let touch a
   slot (a call, a barrier, an atomic or volatile access): the call may change it, and what it holds then
   must be the same. */
bool Interface::is_shared(uint32_t id) const
{
    const SharedSlot &slot = slots.at(id);
    if (!has_events || !slot.is_exposed)
        return false;
    if (slot.differs)
        throw Unsupported("exposed slot of two sizes");
    return true;
}

bool Interface::has_shared_slots() const
{
    unsigned shared = 0;
    for (const auto &[id, slot] : slots)
        shared += is_shared(id);
    return shared != 0;
}

bool Interface::is_held() const
{
    return (reach != Reach::Everything && has_outside_pointer) ||
           (reach == Reach::NumbersHeld && has_summed_pointer);
}

bool Interface::round_trips_fold() const
{
    return !source_round_trips != !target_round_trips;
}

std::vector<std::string_view> Interface::assumptions() const
{
    std::vector<std::string_view> all;
    if (round_trips_fold() && source_round_trips)
        all.push_back("an address made a number and a pointer again reaches "
                      "what it did");
    if (reach != Reach::Everything && has_outside_pointer)
        all.push_back("a pointer stays in the object it points at");
    if (reach == Reach::NumbersHeld && has_summed_pointer)
        all.push_back("a number made of one address stays in that object");
    if (has_overlaid_slots)
        all.push_back("slots that share bytes are apart");
    if (target_result_bits < result_bits)
        all.push_back("the caller reads as little of the result as the pass "
                      "says");
    if (has_new_tag)
        all.push_back("the alias tags the pass set are right");
    /* (Alive2 puts its own slots above 2^63 and everything else below, once a function has one) */
    unsigned private_slots = 0;
    for (const auto &[id, slot] : slots)
        private_slots += id < memory_parameter_id(0) && !is_shared(id);
    if (private_slots && (has_address_as_number || pointers_are_words))
        all.push_back("outside memory is below 2^63");
    if (!pointers_are_words &&
        ((loads_pointer && stores_parts) || (stores_pointer && loads_parts)))
        all.push_back("no part of a pointer is written or read as a number");
    return all;
}

IR::Function translate(const vir::Function &f, const vir::Unit &u,
                       const std::vector<uint32_t> &slot_ids,
                       const Interface &interface)
{
    return Translator(f, u, slot_ids, interface).run();
}

} // namespace virprove
