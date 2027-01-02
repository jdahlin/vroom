/*
 * vectors.cpp: C's vectors (GNU's vector_size, clang's ext_vector_type) through codegen::gen::VectorCode: what an
 * expression of one is made of, their lanes, and how functions pass them.  The value of one is the address of an
 * object that has it, as a record's is.
 */
#include <algorithm>
#include <array>
#include <optional>
#include <stdint.h>

#include "codegen/vector-code.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "frontend/lex/lex.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::Binary;
using codegen::gen::Field;
using codegen::gen::is_extended;
using codegen::gen::is_half;
using codegen::gen::LaneOperator;
using codegen::gen::LaneUnary;
using codegen::gen::PassingRules;
using codegen::gen::scalar_is_float;
using codegen::gen::Vector;
using codegen::gen::VectorCode;
using codegen::gen::VectorShape;
using Kind = AstNodeKind;

/* ---------------- types ---------------- */

codegen::gen::VectorRegisters Lowering::registers_of(SymbolId of) const
{
    const auto s = static_cast<uint32_t>(of);
    return {.bytes = ast_builder_vector_bytes(unit, s),
            .integer_bytes = ast_builder_integer_vector_bytes(unit, s),
            .byte_shuffle = ast_builder_has_byte_shuffle(unit, s),
            .is_wasm =
                ast_builder_has_wasm_feature(unit, ::wasm::FeatureSimd128),
            .is_arm64 = target != vir::Target::X8664linux &&
                        !vir::target_is_wasm(target) &&
                        !ast_builder_options(unit)->general_regs_only};
}

PassingRules Lowering::rules() const
{
    PassingRules made = {.target = target,
                         .microsoft = microsoft,
                         .vector_bytes = registers.bytes};
    if (vir::target_is_wasm(target)) {
        made.binary128_align =
            type_of(ast_builder_type_basic(AstTypeKind::LongDouble)).align;
        made.wasm_simd = registers.is_wasm;
    }
    return made;
}

VectorCode Lowering::vectors()
{
    return {*b, target, registers, rules(), unit->o->opt != 0};
}

uint32_t Lowering::lanes_of(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    return type.ext ? type.ext : type.n;
}

/* the vector of type t at `at`; no lanes: declined */
Vector Lowering::vector_at(AstQualifiedType t, Value at)
{
    const Ctype &type = type_of(t);
    const bool packed = type_of(type.base).kind == AstTypeKind::Bool;
    const WideKind wide = wide_kind(type.base);
    const auto lane = scalar_of(type.base);
    if (!packed && !lane && wide == WideKind::None) {
        decline("a vector of these elements");
        return {};
    }
    Vector made = codegen::gen::vector_shape(
        lanes_of(t), lane.value_or(Scalar::I32), wide, packed, type.size,
        std::max<uint32_t>(type.align, 1));
    made.at = at;
    return made;
}

/* ---------------- objects ---------------- */

/* of an object of type t, a vector through whole registers */
void Lowering::copy_object(const Place &to, const Place &from,
                           AstQualifiedType t)
{
    const uint64_t size = type_of(t).size;
    if (to.is_volatile || from.is_volatile)
        vectors().volatile_copy(to, from, size);
    else if (!is_vector(t))
        b->copy(to.address, to.align, from.address, from.align, size);
    else
        vectors().copy(to.address, to.align, from.address, from.align, size);
}

/* the address of an object that has p's value and the alignment of its type t (C11 6.7.3p7: one that is volatile is
   read here, all of it) */
Value Lowering::aligned_object(const Place &p, AstQualifiedType t)
{
    if (!p.is_volatile && p.align >= type_of(t).align)
        return p.address;
    const Place made = {.address = record_slot(t), .align = type_of(t).align};
    copy_object(made, p, t);
    return made.address;
}

/* e's value in an object that nothing else writes */
static bool is_own_object(Tree e)
{
    while (e.kind() == Kind::Cast && as<CastTree>(e).cast() == AstCastKind::Nop)
        e = as<CastTree>(e).operand();
    return e.kind() == Kind::Binary || e.kind() == Kind::Unary ||
           e.kind() == Kind::Call || e.kind() == Kind::Builtin;
}

/* before: what is evaluated after it, and may write what it is read from */
Value Lowering::object_before(Tree e, Tree before)
{
    const Value v = object(e);
    if (is_declined() || is_own_object(e) || is_only_its_value(before))
        return v;
    const uint32_t align = type_of(e.type()).align;
    const Place held = {.address = record_slot(e.type()), .align = align};
    copy_object(held, {.address = v, .align = align}, e.type());
    return held.address;
}

/* ---------------- operators ---------------- */

/* the scalar e as a lane of `of` */
Value Lowering::lane_of(Tree e, AstQualifiedType element, const Vector &of)
{
    const auto from = number_of(e.type()), to = number_of(element);
    Value v = value(e);
    if (is_declined())
        return {};
    if (from && to)
        v = converted(v, *from, *to);
    return vectors().lane_value(v, of);
}

/* an operand of an operator on vectors of type t: an object, or a scalar that is in every lane */
Vector Lowering::vector_operand(Tree e, AstQualifiedType t, Tree before)
{
    Tree scalar_part;
    if (!is_vector(e.type()))
        scalar_part = e;
    else if (e.kind() == Kind::Cast &&
             as<CastTree>(e).cast() == AstCastKind::Splat)
        scalar_part = as<CastTree>(e).operand();
    if (!scalar_part) {
        Value at;
        if (before)
            at = object_before(e, before);
        else
            at = object(e);
        if (is_declined())
            return {};
        return vector_at(e.type(), at);
    }
    Vector made = vector_at(t, {});
    if (is_declined())
        return {};
    const Value lane = lane_of(scalar_part, type_of(t).base, made);
    if (is_declined())
        return {};
    if (made.plain()) {
        made.every = lane;
        return made;
    }
    made.at = record_slot(t);
    vectors().splat(made, lane);
    return made;
}

static LaneOperator lane_operator(int token)
{
    if (const auto how = comparison(token))
        return *how;
    return operation(token);
}

/* x op y of type t, in a new object */
Value Lowering::vector_operation(int token, AstQualifiedType t, Vector x,
                                 Vector y)
{
    const Vector out = vector_at(t, record_slot(t));
    if (is_declined())
        return {};
    VectorCode code = vectors();
    const LaneOperator which = lane_operator(token);
    /* (16 bytes of two objects are VIR's own operations first) */
    if ((out.size != 16 || x.every.id || y.every.id) &&
        code.whole(which, out, x, y))
        return out.at;
    for (Vector *v : {&x, &y}) {
        if (!v->every.id)
            continue;
        const Value lane = v->every;
        v->every = {};
        v->at = slot(v->size, std::max<uint32_t>(v->align, 16));
        code.splat(*v, lane);
    }
    if (!code.binary(which, out, x, y))
        decline("this operator of vectors");
    return out.at;
}

/* [impl.clang]: the lanes of an operand that is a vector of halves, as floats in a slot; an operation that keeps
   excess precision is not rounded */
Value Lowering::vector_floats(Tree e, AstQualifiedType t, Tree before)
{
    const Vector shape = vector_at(t, {});
    if (is_declined())
        return {};
    if (!is_vector(e.type()) || !keeps_excess(e, shape.half)) {
        const Vector x = vector_operand(e, t, before);
        if (is_declined())
            return {};
        return vectors().float_lanes(x);
    }
    if (e.kind() == Kind::Binary) {
        const auto pair = as<BinaryTree>(e);
        const Value x = vector_floats(pair.left(), t, pair.right());
        const Value y = vector_floats(pair.right(), t, {});
        if (is_declined())
            return {};
        return vectors().float_arithmetic(operation(pair.token()), shape.lanes,
                                          x, y);
    }
    const auto one = as<UnaryTree>(e);
    const Value x = vector_floats(one.operand(), t, {});
    if (is_declined() || one.token() == lex::LexTokenPlus)
        return x;
    return vectors().float_negated(shape.lanes, x);
}

/* y ^ ((x ^ y) & (x < y)), or >, of variables: the front end's least or greatest of two vectors of integers */
std::optional<Value> Lowering::vector_choice(BinaryTree e)
{
    auto stripped = [this](Tree tree) {
        while (tree.kind() == Kind::Cast &&
               as<CastTree>(tree).cast() == AstCastKind::Nop &&
               is_vector(as<CastTree>(tree).operand().type()))
            tree = as<CastTree>(tree).operand();
        return tree;
    };
    if (e.token() != lex::LexTokenCaret || e.right().kind() != Kind::Binary)
        return {};
    const auto masked = as<BinaryTree>(e.right());
    if (masked.token() != lex::LexTokenAmpersand ||
        masked.left().kind() != Kind::Binary)
        return {};
    const auto difference = as<BinaryTree>(masked.left());
    const Tree condition = stripped(masked.right());
    if (difference.token() != lex::LexTokenCaret ||
        condition.kind() != Kind::Binary)
        return {};
    const auto compared = as<BinaryTree>(condition);
    const bool is_greatest = compared.token() == lex::LexTokenGreater;
    if (!is_greatest && compared.token() != lex::LexTokenLess)
        return {};
    const std::array<Tree, 5> read = {
        stripped(compared.left()), stripped(compared.right()),
        stripped(difference.left()), stripped(difference.right()),
        stripped(e.left())};
    for (size_t i = 0; i < read.size(); i++) {
        /* (the third is the first again, the last two the second) */
        constexpr std::array<size_t, 5> same = {0, 1, 0, 1, 1};
        if (read[i].kind() != Kind::Variable || is_volatile(read[i].type()) ||
            as<VariableTree>(read[i]).symbol() !=
                as<VariableTree>(read[same[i]]).symbol())
            return {};
    }
    /* (with the comparison's sign, whatever the variables') */
    const AstQualifiedType t = compared.left().type();
    if (!is_vector(t) || !is_vector(compared.right().type()))
        return {};
    const Vector x = vector_at(t, object(compared.left()));
    const Vector y = vector_at(t, object(compared.right()));
    if (is_declined() || !x.has_scalar_lanes() || scalar_is_float(x.lane))
        return {};
    const Vector out = vector_at(t, record_slot(t));
    VectorCode code = vectors();
    bool made = false;
    if (is_greatest)
        made = code.operations().greatest(out.lane_operand(), x.lane, out.lanes,
                                          x.lane_operand(), y.lane_operand());
    else
        made = code.operations().least(out.lane_operand(), x.lane, out.lanes,
                                       x.lane_operand(), y.lane_operand());
    if (!made)
        return {};
    return out.at;
}

Value Lowering::vector_binary(BinaryTree e)
{
    if (const auto chosen = vector_choice(e))
        return *chosen;
    /* (a scalar's type is the other's element) */
    AstQualifiedType t = e.left().type();
    if (!is_vector(t))
        t = e.right().type();
    if (is_half(wide_kind(type_of(t).base))) {
        const Value x = vector_floats(e.left(), t, e.right());
        const Value y = vector_floats(e.right(), t, {});
        const Vector out = vector_at(e.type(), record_slot(e.type()));
        if (is_declined())
            return {};
        vectors().of_floats(lane_operator(e.token()), out, x, y);
        return out.at;
    }
    const Vector x = vector_operand(e.left(), t, e.right());
    const Vector y = vector_operand(e.right(), t, {});
    if (is_declined())
        return {};
    return vector_operation(e.token(), e.type(), x, y);
}

Value Lowering::vector_unary(UnaryTree e)
{
    const AstQualifiedType t = e.type();
    const Value from = object(e.operand());
    if (is_declined() || e.token() == lex::LexTokenPlus)
        return from;
    LaneUnary which = LaneUnary::Negate;
    if (e.token() == lex::LexTokenTilde)
        which = LaneUnary::Complement;
    const Vector x = vector_at(e.operand().type(), from);
    const Vector out = vector_at(t, record_slot(t));
    if (!is_declined() && !vectors().unary(which, out, x))
        decline("this operator of a vector");
    return out.at;
}

/* ---------------- conversions, shuffles, lanes ---------------- */

Value Lowering::vector_cast(CastTree e)
{
    const AstQualifiedType t = e.type();
    if (e.cast() != AstCastKind::Splat) {
        decline("this conversion to a vector");
        return {};
    }
    const Vector out = vector_at(t, record_slot(t));
    const Value lane = lane_of(e.operand(), type_of(t).base, out);
    if (!is_declined())
        vectors().splat(out, lane);
    return out.at;
}

/* __builtin_shufflevector and __builtin_convertvector */
Value Lowering::vector_shuffle(BuiltinTree e)
{
    const TreeList arguments = e.arguments();
    const Tree first = arguments[0], second = arguments[1];
    const Value x = object_before(first, second);
    const Value y = object(second);
    const Vector out = vector_at(e.type(), record_slot(e.type()));
    if (is_declined())
        return {};
    common::Owned<common::vector<int64_t>> lanes;
    for (uint32_t i = 2; i < arguments.size() && lanes.size() < out.lanes; i++)
        lanes.push_back(
            static_cast<int64_t>(constant(arguments[i]).value_or(-1)));
    while (lanes.size() < out.lanes)
        lanes.push_back(-1);
    const VectorCode::Pair from = {vector_at(first.type(), x),
                                   vector_at(second.type(), y)};
    if (!vectors().shuffle(out, from,
                           common::vspan(lanes.data(), lanes.size())))
        decline("this shuffle");
    return out.at;
}

Value Lowering::vector_converted(BuiltinTree e)
{
    const Tree operand = e.arguments()[0];
    const Value from = object(operand);
    const Vector out = vector_at(e.type(), record_slot(e.type()));
    if (is_declined())
        return {};
    if (!vectors().convert(out, vector_at(operand.type(), from)))
        decline("this conversion of a vector");
    return out.at;
}

/* ... of packed bits, stored a byte at a time */
void Lowering::bit_list(InitializerTree list, const Vector &out)
{
    Value byte = b->integer(vir::Type::I32, 0);
    uint64_t end = 0;
    for (uint32_t i = 0; i < list.size(); i++) {
        const auto of = list.elements(i);
        const Scalar from = scalar(of.value.type());
        Value bit = value(of.value);
        if (is_declined())
            return;
        bit = b->convert(bit, from, Scalar::Bool);
        for (uint64_t at = of.first; at <= of.last; at++) {
            if (at % 8 == 0)
                byte = bit;
            else
                byte = b->binary(
                    Binary::Or, byte,
                    b->shift_left(bit, static_cast<uint32_t>(at % 8), false),
                    false, false);
            end = at + 1;
            if (end % 8 == 0)
                vectors().store(out, at / 8, byte);
        }
    }
    if (end % 8)
        vectors().store(out, end / 8, byte);
}

/* { ... } of a vector; is_filled: `to` has zeros */
void Lowering::vector_list(InitializerTree list, AstQualifiedType t,
                           const Place &to, bool is_filled)
{
    Vector out = vector_at(t, to.address);
    if (is_declined())
        return;
    out.align = to.align;
    const AstQualifiedType element = type_of(t).base;
    uint64_t given = 0;
    bool is_zero = true;
    for (uint32_t i = 0; i < list.size(); i++) {
        const auto of = list.elements(i);
        given += of.last - of.first + 1;
        const auto known = constant(of.value);
        is_zero &= of.value.kind() == Kind::Zero || (known && !*known);
        if (is_vector(of.value.type()) || of.last >= out.lanes) {
            decline("a vector's initializer");
            return;
        }
    }
    VectorCode code = vectors();
    /* (its lanes are put together in a register: a load of the whole is not forwarded from stores of them) */
    const bool in_register = !is_zero && out.has_scalar_lanes() &&
                             out.size == 16 && out.step >= 4 &&
                             code.integer_register(16) != vir::Type::Void;
    if (!is_filled && !in_register && (is_zero || given < out.lanes))
        b->fill(out.at, out.align, 0, out.size);
    if (is_zero)
        return;
    if (out.packed) {
        bit_list(list, out);
        return;
    }
    vir::Type type = vir::Type::I32x4;
    if (out.lane == Scalar::F32)
        type = vir::Type::F32x4;
    else if (out.lane == Scalar::F64)
        type = vir::Type::F64x2;
    else if (out.step == 8)
        type = vir::Type::I64x2;
    Value held;
    if (in_register)
        held = b->splat_lanes(type, code.constant(out.lane, 0));
    for (uint32_t i = 0; i < list.size(); i++) {
        const auto of = list.elements(i);
        Value lane;
        if (out.words != WideKind::None)
            lane = value(of.value);
        else
            lane = lane_of(of.value, element, out);
        if (is_declined())
            return;
        for (uint64_t at = of.first; at <= of.last; at++) {
            if (in_register)
                held =
                    b->insert_lane(type, held, lane, static_cast<uint32_t>(at));
            else if (out.words != WideKind::None)
                code.copy_lane(out, at, lane);
            else
                code.store(out, at, lane);
        }
    }
    if (in_register)
        b->store_vector(out.at, held, out.align);
}

/* a bit of a vector of bool: where its byte is, and which one it is there */
Lowering::BitLane Lowering::bit_lane(IndexTree e)
{
    const Value at = value(e.pointer());
    if (is_declined())
        return {};
    const Scalar from = scalar(e.subscript().type());
    const Value index = value(e.subscript());
    if (is_declined())
        return {};
    return {.vector = at, .index = b->convert(index, from, Scalar::I64)};
}

Value Lowering::load_bit(const BitLane &lane)
{
    return b->convert(vectors().packed_lane(lane.vector, lane.index),
                      Scalar::U64, Scalar::Bool);
}

void Lowering::store_bit(const BitLane &lane, Value v)
{
    VectorCode code = vectors();
    const Place byte = {
        .address = b->offset(lane.vector,
                             code.op(Binary::Shr, lane.index, code.word(3))),
        .scalar = Scalar::U8,
        .align = 1};
    const Value bit = code.op(Binary::And, lane.index, code.word(7));
    const Value old = b->convert(b->load(byte), Scalar::U8, Scalar::U64);
    const Value others =
        code.op(Binary::And, old,
                code.op(Binary::Xor, code.op(Binary::Shl, code.word(1), bit),
                        code.word(~uint64_t{0})));
    const Value made = code.op(
        Binary::Or, others,
        code.op(Binary::Shl, b->convert(v, Scalar::Bool, Scalar::U64), bit));
    b->store(byte, b->convert(made, Scalar::U64, Scalar::U8));
}

/* ---------------- assignments ---------------- */

/* v op= w: the right side, then the object, as clang */
Value Lowering::vector_compound(AssignTree e)
{
    const AstQualifiedType t = e.left().type();
    const Tree right = e.right();
    const bool of_halves = is_half(wide_kind(type_of(t).base));
    Value floats;
    Vector y;
    if (of_halves)
        floats = vector_floats(right, t, {});
    else
        y = vector_operand(right, t, e.left());
    const Place to = lvalue(e.left());
    if (is_declined())
        return {};
    const Vector x = vector_at(t, aligned_object(to, t));
    Value made;
    if (of_halves) {
        const Vector out = vector_at(t, record_slot(t));
        vectors().of_floats(lane_operator(e.token()), out,
                            vectors().float_lanes(x), floats);
        made = out.at;
    } else {
        made = vector_operation(e.token(), t, x, y);
    }
    if (is_declined())
        return {};
    copy_object(to, {.address = made, .align = type_of(t).align}, t);
    return made;
}

/* ---------------- how a function passes one ---------------- */

bool Lowering::vector_passed_as(AstQualifiedType t, bool result,
                                Passing &out) const
{
    const Ctype &type = type_of(t);
    const WideKind kind = wide_kind(type.base);
    /* [impl.clang]: one long double is passed as itself, several in memory */
    if (is_extended(kind)) {
        if (type.size == 16)
            out = codegen::gen::wide_passing(rules(), kind, result);
        else
            out = PassingRules::in_memory({.size = type.size,
                                           .align = type.align,
                                           .natural_align = type.align},
                                          result);
        return true;
    }
    const auto scalar = scalar_of(type.base);
    VectorShape::Lane lane = VectorShape::Lane::Integer;
    if (type_of(type.base).kind == AstTypeKind::Bool)
        lane = VectorShape::Lane::Bit;
    else if (codegen::gen::is_int128(kind))
        lane = VectorShape::Lane::Int128;
    else if (scalar == Scalar::F64)
        lane = VectorShape::Lane::Double;
    else if (!scalar || scalar_is_float(*scalar))
        lane = VectorShape::Lane::Floating;
    const VectorShape shape = {.size = type.size,
                               .align = type.align,
                               .lanes = lanes_of(value_type(t)),
                               .lane = lane};
    if (is_atomic(t))
        return rules().atomic_vector(shape, result, out);
    return rules().vector(shape, result, out);
}

/* a vector at offset `base` of a record */
bool Lowering::vector_fields(AstQualifiedType t, uint64_t base,
                             common::vector<Field> &out) const
{
    const Ctype &type = type_of(t);
    const WideKind kind = wide_kind(type.base);
    const bool sysv = target == vir::Target::X8664linux;
    if (is_extended(kind)) {
        if (type.size == 16)
            return fields_of(type.base, base, out);
        out.push_back({.offset = base, .memory = true});
        return true;
    }
    const bool words = codegen::gen::is_int128(kind);
    if (type.size > 16 && (words || !sysv)) {
        out.push_back({.offset = base, .memory = true});
        return true;
    }
    /* (arm64: clang's rules for i128, which are none of the AAPCS64's) */
    if (words && !sysv)
        return false;
    /* [impl.clang]: one of 1, 2 or 4 bytes is an integer's class */
    if (type.size == 1 || type.size == 2 || type.size == 4) {
        for (uint64_t byte = 0; byte < type.size; byte++)
            out.push_back({.offset = base + byte, .scalar = Scalar::U8});
        return true;
    }
    if ((type.size != 8 && type.size != 16 && type.size != 32 &&
         type.size != 64))
        return false;
    /* [impl.clang] SysV's <1 x double>, as GCC's, is of class MEMORY */
    if (sysv && type.size == 8 && scalar_of(type.base) == Scalar::F64) {
        out.push_back({.offset = base, .memory = true});
        return true;
    }
    out.push_back({.offset = base,
                   .scalar = Scalar::I64,
                   .vector = static_cast<uint8_t>(type.size)});
    return true;
}

} // namespace cc::lower
