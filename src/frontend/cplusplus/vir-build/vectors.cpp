/* vectors: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* AAPCS64 C.3-C.4 and B.4, SysV 3.2.3, as the C lowering's
   virbuild_classify: 16 bytes in one vector register, 8 in a
   floating-point one, a larger one on arm64 by reference */
bool Emitter::vector_passing(QualifiedType t, bool result, Passing &out) const
{
    bool a64 =
        r.target == vir::Target::A64Linux || r.target == vir::Target::A64Darwin;
    if (!a64 && r.target != vir::Target::X8664linux)
        return false;
    uint64_t size = a.size_of_type(t);
    out = {};
    out.size = size;
    out.align = align_of(t);
    uint64_t element = a.size_of_type(record(t).operand);
    if (!a64) {
        /* clang's classes: up to 4 bytes INTEGER, 8 bytes SSE (a
           <1 x double> argument in memory); past the widest register, an
           argument in memory and a result in up to four of them */
        if (size <= 4) {
            out.kind = Passing::Kind::Registers;
            out.pieces = 1;
            out.classes[0] = vir::VirClassInt;
            return true;
        }
        Scalar s = Scalar::I64;
        bool one_double = size == 8 && element == 8 &&
                          scalar_of(record(t).operand, s) &&
                          ::codegen::gen::scalar_is_float(s);
        if (one_double && !result) {
            out.kind = Passing::Kind::Memory;
            return true;
        }
        if (size > 16) {
            /* (a vector of __int128: not yet) */
            if (element > 8 || out.align > 256 || !std::has_single_bit(size))
                return false;
            /* one AVX or AVX-512 register holds it */
            uint8_t whole = vir::VirClassV256;
            if (size == 64)
                whole = vir::VirClassV512;
            if (size <= r.vector_bytes) {
                out.kind = Passing::Kind::Registers;
                out.pieces = 1;
                out.classes[0] = whole;
                return true;
            }
            out.kind = Passing::Kind::Memory;
            if (!result)
                return true;
            if (size > uint64_t{4} * r.vector_bytes) {
                out.kind = Passing::Kind::Result;
                return true;
            }
            out.kind = Passing::Kind::Registers;
            out.pieces = static_cast<uint8_t>(size / r.vector_bytes);
            uint8_t each = vir::VirClassV128;
            if (r.vector_bytes == 32)
                each = vir::VirClassV256;
            else if (r.vector_bytes == 64)
                each = vir::VirClassV512;
            for (uint32_t i = 0; i < out.pieces; i++) {
                out.classes[i] = each;
                out.offsets[i] = static_cast<uint8_t>(i * r.vector_bytes);
            }
            return true;
        }
    }
    if (size == 16 || size == 8) {
        out.kind = Passing::Kind::Registers;
        out.pieces = 1;
        out.classes[0] = vir::VirClassF64;
        if (size == 16)
            out.classes[0] = vir::VirClassV128;
        return true;
    }
    if (!a64 || size <= 16 || out.align > 16)
        return false;
    out.kind = Passing::Kind::Memory;
    if (result)
        out.kind = Passing::Kind::Result;
    return true;
}

/* the vector an operand holds, in a temporary of 16-byte alignment */
bool Emitter::vector_operand(SemanticIndex index, Address &x)
{
    const SemanticNode &n = node(index);
    x = temporary_object(n.type);
    return initialize(x, n.type, index);
}

/* [ext:gnu_vector_size] x = left op right, lane by lane, where VIR has the
   lanes' operation (SPEC-vir.md 7.5.2) */
bool Emitter::vector_binary(const Address &x, QualifiedType t,
                            PreprocessingOpOrPunc op, SemanticIndex left,
                            SemanticIndex right)
{
    if (op == PreprocessingOpOrPunc::Spaceship)
        return refuse("a three-way comparison");
    if (!vector(t))
        return refuse("an operator on this vector");
    Address first, second;
    QualifiedType first_type, second_type;
    if (!vector_side(left, node(right).type, first, first_type) ||
        !vector_side(right, node(left).type, second, second_type))
        return false;
    return vector_apply(x, t, op, first, first_type, second, second_type);
}

/* an operand of a vector operator as a vector object: a scalar one, which
   analysis leaves a scalar (and rejects where it would be truncated),
   converted to the other operand's element type, in every lane */
bool Emitter::vector_side(SemanticIndex index, QualifiedType other, Address &x,
                          QualifiedType &type)
{
    type = node(index).type;
    if (vector(type)) {
        const SemanticNode &n = node(index);
        if (n.kind != SemanticNode::Kind::Conversion ||
            n.conversion() != ConversionKind::VectorSplat)
            return vector_operand(index, x);
        /* [ext:clang_ext_vector_type] a scalar converted to the vector */
        index = n.as<SemanticNode::Kind::Conversion>().operand();
        other = type;
    }
    Scalar element = Scalar::I64, scalar = Scalar::I64;
    if (!vector(other) || !scalar_of(record(other).operand, element) ||
        !scalar_of(node(index).type, scalar) || scalar == Scalar::Ptr)
        return refuse("an operator on this vector");
    Value v;
    const SemanticNode &given = node(index);
    if (given.evaluation == Constness::Constant &&
        !::codegen::gen::scalar_is_float(scalar) &&
        !::codegen::gen::scalar_is_float(element)) {
        /* (a constant stays one: a division by it is a shift or a multiply) */
        const int unused =
            64 - 8 * static_cast<int>(::codegen::gen::scalar_size(element));
        uint64_t bits = static_cast<uint64_t>(given.value) << unused;
        auto lane = static_cast<int64_t>(bits >> unused);
        if (::codegen::gen::scalar_is_signed(element))
            lane = static_cast<int64_t>(bits) >> unused;
        v = b->integer(::codegen::gen::scalar_type(element), lane);
    } else {
        v = value(index);
        if (!v)
            return false;
        v = b->convert(v, scalar, element);
    }
    type = other;
    x = {.align = align_of(other), .every = v};
    return true;
}

/* the operation of a vector operator that is no comparison */
static Optional<Binary> lane_arithmetic(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        return Binary::Add;
    case PreprocessingOpOrPunc::Minus:
        return Binary::Sub;
    case PreprocessingOpOrPunc::Star:
        return Binary::Mul;
    case PreprocessingOpOrPunc::Slash:
        return Binary::Div;
    case PreprocessingOpOrPunc::Percent:
        return Binary::Rem;
    case PreprocessingOpOrPunc::Ampersand:
        return Binary::And;
    case PreprocessingOpOrPunc::Bar:
        return Binary::Or;
    case PreprocessingOpOrPunc::Caret:
        return Binary::Xor;
    case PreprocessingOpOrPunc::LessLess:
        return Binary::Shl;
    case PreprocessingOpOrPunc::GreaterGreater:
        return Binary::Shr;
    default:
        return none_value;
    }
}

static Optional<Compare> lane_comparison(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        return Compare::Eq;
    case PreprocessingOpOrPunc::ExclamationEqual:
        return Compare::Ne;
    case PreprocessingOpOrPunc::Less:
        return Compare::Lt;
    case PreprocessingOpOrPunc::LessEqual:
        return Compare::Le;
    case PreprocessingOpOrPunc::Greater:
        return Compare::Gt;
    case PreprocessingOpOrPunc::GreaterEqual:
        return Compare::Ge;
    default:
        return none_value;
    }
}

::codegen::gen::LaneOperations Emitter::lane_operations() const
{
    return {*b,
            r.unit,
            r.vector_bytes,
            r.integer_vector_bytes,
            r.byte_shuffle,
            !r.keep_variables};
}

/* x = first op second in whole registers; false, with nothing built: not
   with the function's instructions */
bool Emitter::vector_registers(const Address &x, QualifiedType t,
                               PreprocessingOpOrPunc op, const Address &first,
                               QualifiedType first_type, const Address &second,
                               QualifiedType second_type)
{
    Scalar to = Scalar::I64, s = Scalar::I64, other = Scalar::I64;
    if (r.target != vir::Target::X8664linux ||
        !scalar_of(record(t).operand, to) ||
        !scalar_of(record(first_type).operand, s) ||
        !scalar_of(record(second_type).operand, other) ||
        ::codegen::gen::scalar_size(s) != ::codegen::gen::scalar_size(to) ||
        ::codegen::gen::scalar_size(s) != ::codegen::gen::scalar_size(other) ||
        ::codegen::gen::scalar_is_float(s) !=
            ::codegen::gen::scalar_is_float(other) ||
        record(first_type).bound != record(t).bound ||
        record(second_type).bound != record(t).bound || x.align < 8 ||
        first.align < 8 || second.align < 8)
        return false;
    const uint64_t count = record(t).bound;
    auto operations = lane_operations();
    if (auto comparison = lane_comparison(op))
        return ::codegen::gen::scalar_is_signed(s) ==
                   ::codegen::gen::scalar_is_signed(other) &&
               operations.compare(lane_operand(x), *comparison, s, count,
                                  lane_operand(first), lane_operand(second));
    auto o = lane_arithmetic(op);
    return o && operations.binary(lane_operand(x), *o, s, count,
                                  lane_operand(first), lane_operand(second));
}

/* the operand's object made, where it is a scalar in every lane */
void Emitter::splat_object(Address &x, QualifiedType t)
{
    if (!x.every)
        return;
    Value v = x.every;
    x = temporary_object(t);
    vector_splat(x, t, v);
}

/* the scalar v, of t's element type, in every lane of x */
void Emitter::vector_splat(const Address &x, QualifiedType t, Value v)
{
    Scalar element = Scalar::I64;
    if (!scalar_of(record(t).operand, element))
        return;
    if (x.align >= 8 &&
        lane_operations().splat(lane_operand(x), element, record(t).bound, v))
        return;
    uint64_t step = ::codegen::gen::scalar_size(element);
    for (uint64_t at = 0; at < a.size_of_type(t); at += step)
        b->store({.address = b->offset(x.at, static_cast<int64_t>(at)),
                  .scalar = element,
                  .align = align_at(x.align, at)},
                 v);
}

/* x = first op second, the operands vector objects: one instruction where
   VIR has the lanes' operation (SPEC-vir.md 7.5.2), else lane by lane */
bool Emitter::vector_apply(const Address &x, QualifiedType t,
                           PreprocessingOpOrPunc op, const Address &given_first,
                           QualifiedType first_type,
                           const Address &given_second,
                           QualifiedType second_type)
{
    Scalar element = Scalar::I64;
    if (!vector(t) || !vector(first_type) || !vector(second_type) ||
        !scalar_of(record(t).operand, element))
        return refuse("an operator on this vector");
    Scalar of_first = Scalar::I64;
    /* (16 bytes of two objects: VIR's own operations below first, which its
       passes know) */
    bool registers =
        a.size_of_type(t) != 16 || given_first.every || given_second.every;
    if (registers && vector_registers(x, t, op, given_first, first_type,
                                      given_second, second_type))
        return true;
    Address first = given_first, second = given_second;
    splat_object(first, first_type);
    splat_object(second, second_type);
    if (a.size_of_type(t) != 16 || a.size_of_type(first_type) != 16 ||
        !scalar_of(record(first_type).operand, of_first) ||
        ::codegen::gen::scalar_size(of_first) !=
            ::codegen::gen::scalar_size(element))
        return vector_lanes(x, t, op, first, first_type, second, second_type);
    uint32_t lane = ::codegen::gen::scalar_size(element);
    bool floating = ::codegen::gen::scalar_is_float(element);
    ::codegen::gen::Binary o = ::codegen::gen::Binary::Add;
    bool bitwise = false, built = false;
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        built = floating || lane >= 2;
        break;
    case PreprocessingOpOrPunc::Minus:
        o = ::codegen::gen::Binary::Sub;
        built = floating || lane >= 2;
        break;
    case PreprocessingOpOrPunc::Star:
        o = ::codegen::gen::Binary::Mul;
        built = floating || lane == 4;
        break;
    case PreprocessingOpOrPunc::Slash:
        o = ::codegen::gen::Binary::Div;
        built = floating;
        break;
    case PreprocessingOpOrPunc::Ampersand:
        o = ::codegen::gen::Binary::And;
        bitwise = true;
        built = !floating;
        break;
    case PreprocessingOpOrPunc::Bar:
        o = ::codegen::gen::Binary::Or;
        bitwise = true;
        built = !floating;
        break;
    case PreprocessingOpOrPunc::Caret:
        o = ::codegen::gen::Binary::Xor;
        bitwise = true;
        built = !floating;
        break;
    default:
        break;
    }
    if (!built)
        return vector_registers(x, t, op, first, first_type, second,
                                second_type) ||
               vector_lanes(x, t, op, first, first_type, second, second_type);
    vir::Type type = vir::Type::I64x2;
    if (floating && lane == 4)
        type = vir::Type::F32x4;
    else if (floating)
        type = vir::Type::F64x2;
    else if (!bitwise && lane == 4)
        type = vir::Type::I32x4;
    else if (!bitwise && lane == 2)
        type = vir::Type::I16x8;
    Value l = b->load_vector(first.at, type, first.align);
    Value m = b->load_vector(second.at, type, second.align);
    Value made = b->binary(o, l, m, false, false);
    if (x.align >= 8) {
        b->store_vector(x.at, made, x.align);
        return true;
    }
    Address held = temporary_object(t);
    b->store_vector(held.at, made, held.align);
    copy_object(x, held, t);
    return true;
}

/* [ext:gnu_vector_size] one lane at a time: comparisons give -1 or 0,
   integer arithmetic wraps */
bool Emitter::vector_lanes(const Address &x, QualifiedType t,
                           PreprocessingOpOrPunc op, const Address &first,
                           QualifiedType first_type, const Address &second,
                           QualifiedType second_type)
{
    Scalar to = Scalar::I64, left = Scalar::I64, right = Scalar::I64;
    if (!scalar_of(record(t).operand, to) ||
        !scalar_of(record(first_type).operand, left) ||
        !scalar_of(record(second_type).operand, right) ||
        ::codegen::gen::scalar_size(left) !=
            ::codegen::gen::scalar_size(right) ||
        ::codegen::gen::scalar_is_float(left) !=
            ::codegen::gen::scalar_is_float(right) ||
        record(first_type).bound != record(t).bound ||
        record(second_type).bound != record(t).bound)
        return refuse("an operator on this vector");
    bool is_signed = ::codegen::gen::scalar_is_signed(left);
    bool comparison = false, logical = false, by_sign = false;
    Compare c = Compare::Eq;
    ::codegen::gen::Binary o = ::codegen::gen::Binary::Add;
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        comparison = true;
        break;
    case PreprocessingOpOrPunc::ExclamationEqual:
        comparison = true;
        c = Compare::Ne;
        break;
    case PreprocessingOpOrPunc::Less:
        comparison = by_sign = true;
        c = Compare::Lt;
        break;
    case PreprocessingOpOrPunc::LessEqual:
        comparison = by_sign = true;
        c = Compare::Le;
        break;
    case PreprocessingOpOrPunc::Greater:
        comparison = by_sign = true;
        c = Compare::Gt;
        break;
    case PreprocessingOpOrPunc::GreaterEqual:
        comparison = by_sign = true;
        c = Compare::Ge;
        break;
    case PreprocessingOpOrPunc::AmpersandAmpersand:
        logical = true;
        o = ::codegen::gen::Binary::And;
        break;
    case PreprocessingOpOrPunc::BarBar:
        logical = true;
        o = ::codegen::gen::Binary::Or;
        break;
    case PreprocessingOpOrPunc::Plus:
        break;
    case PreprocessingOpOrPunc::Minus:
        o = ::codegen::gen::Binary::Sub;
        break;
    case PreprocessingOpOrPunc::Star:
        o = ::codegen::gen::Binary::Mul;
        break;
    case PreprocessingOpOrPunc::Slash:
        o = ::codegen::gen::Binary::Div;
        by_sign = true;
        break;
    case PreprocessingOpOrPunc::Percent:
        o = ::codegen::gen::Binary::Rem;
        by_sign = true;
        break;
    case PreprocessingOpOrPunc::Ampersand:
        o = ::codegen::gen::Binary::And;
        break;
    case PreprocessingOpOrPunc::Bar:
        o = ::codegen::gen::Binary::Or;
        break;
    case PreprocessingOpOrPunc::Caret:
        o = ::codegen::gen::Binary::Xor;
        break;
    case PreprocessingOpOrPunc::LessLess:
        o = ::codegen::gen::Binary::Shl;
        break;
    case PreprocessingOpOrPunc::GreaterGreater:
        o = ::codegen::gen::Binary::Shr;
        break;
    default:
        return refuse("an operator on this vector");
    }
    if (by_sign && is_signed != ::codegen::gen::scalar_is_signed(right))
        return refuse("an operator on vectors of mixed signedness");
    uint64_t step = ::codegen::gen::scalar_size(to);
    for (uint64_t i = 0; i < record(t).bound; i++) {
        Value l = load_lane(first, left, i);
        Value m = load_lane(second, right, i);
        Value made;
        if (comparison) {
            made = lane_mask(b->compare(c, l, m, is_signed), to);
        } else if (logical) {
            Value p = b->compare(Compare::Ne, l, constant(left, 0), false);
            Value q = b->compare(Compare::Ne, m, constant(right, 0), false);
            made = lane_mask(b->binary(o, p, q, false, false), to);
        } else {
            made = b->binary(o, l, m, is_signed, false);
        }
        b->store({.address = b->offset(x.at, static_cast<int64_t>(i * step)),
                  .scalar = to,
                  .align = align_at(x.align, i * step)},
                 made);
    }
    return true;
}

/* __builtin_reduce_and, _or and _xor of packed bits (their op 12 to 14) */
Value Emitter::bool_reduction(const SemanticNode &n, Scalar s)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    const uint8_t builtin = vector_node.builtin();
    if (builtin < 12 || builtin > 14)
        return refused("a reduction of this vector");
    Address held;
    if (!materialize(vector_node.left(), held))
        return {};
    uint64_t lanes = record(node(vector_node.left()).type).bound;
    Value bits = b->integer(vir::Type::I64, 0);
    for (uint64_t i = 0; i * 8 < lanes; i++) {
        Value byte =
            b->convert(load_lane(held, Scalar::U8, i), Scalar::U8, Scalar::U64);
        bits = b->binary(
            Binary::Or, bits,
            b->binary(Binary::Shl, byte,
                      b->integer(vir::Type::I64, static_cast<int64_t>(i * 8)),
                      false, false),
            false, false);
    }
    uint64_t mask = UINT64_MAX;
    if (lanes < 64)
        mask = (uint64_t{1} << lanes) - 1;
    Value all = b->integer(vir::Type::I64, static_cast<int64_t>(mask));
    bits = b->binary(Binary::And, bits, all, false, false);
    Value made;
    if (builtin == 12)
        made = b->compare(Compare::Eq, bits, all, false);
    else if (builtin == 13)
        made =
            b->compare(Compare::Ne, bits, b->integer(vir::Type::I64, 0), false);
    else {
        for (int shift = 32; shift; shift /= 2)
            bits = b->binary(Binary::Xor, bits,
                             b->binary(Binary::Shr, bits,
                                       b->integer(vir::Type::I64, shift), false,
                                       false),
                             false, false);
        made =
            b->convert(b->binary(Binary::And, bits,
                                 b->integer(vir::Type::I64, 1), false, false),
                       Scalar::U64, Scalar::I32);
    }
    return b->convert(made, Scalar::I32, s);
}

/* a lane of packed bits, read */
Value Emitter::bool_lane(const SemanticNode &n, Scalar s)
{
    auto subscript = n.as<SemanticNode::Kind::Subscript>();
    Address x;
    if (!address_of(subscript.base(), x))
        return {};
    Value index = value(subscript.index());
    Scalar from = Scalar::I64;
    if (!index || !scalar_of(node(subscript.index()).type, from))
        return {};
    Value i = b->convert(index, from, Scalar::U64);
    Value byte_at =
        b->binary(Binary::Shr, i, b->integer(vir::Type::I64, 3), false, false);
    Value byte = b->load({.address = b->offset(x.at, byte_at),
                          .scalar = Scalar::U8,
                          .align = 1});
    Value bit =
        b->binary(Binary::And, i, b->integer(vir::Type::I64, 7), false, false);
    Value shifted =
        b->binary(Binary::Shr, b->convert(byte, Scalar::U8, Scalar::U64), bit,
                  false, false);
    Value low = b->binary(Binary::And, shifted, b->integer(vir::Type::I64, 1),
                          false, false);
    return b->convert(low, Scalar::U64, s);
}

Value Emitter::load_lane(const Address &x, Scalar s, uint64_t i)
{
    uint64_t at = i * ::codegen::gen::scalar_size(s);
    return b->load({.address = b->offset(x.at, static_cast<int64_t>(at)),
                    .scalar = s,
                    .align = align_at(x.align, at)});
}

/* an i32 0 or 1 as a lane of all zeros or all ones */
Value Emitter::lane_mask(Value truth_value, Scalar to)
{
    return b->negate(b->convert(truth_value, Scalar::I32, to));
}

/* x = op held in whole registers, count lanes of s */
bool Emitter::unary_registers(const Address &x, PreprocessingOpOrPunc op,
                              Scalar s, uint64_t count, const Address &held)
{
    auto operations = lane_operations();
    if (op == PreprocessingOpOrPunc::Minus)
        return operations.negate(lane_operand(x), s, count, lane_operand(held));
    if (op == PreprocessingOpOrPunc::Tilde)
        return operations.complement(lane_operand(x), s, count,
                                     lane_operand(held));
    if (op == PreprocessingOpOrPunc::Exclamation)
        return operations.compare(lane_operand(x), Compare::Eq, s, count,
                                  lane_operand(held),
                                  {.every = constant(s, 0)});
    return false;
}

/* [expr.unary.op] lane by lane */
bool Emitter::vector_unary(const Address &x, QualifiedType t,
                           PreprocessingOpOrPunc op, SemanticIndex operand)
{
    Scalar to = Scalar::I64, from = Scalar::I64;
    QualifiedType source = node(operand).type;
    if (!vector(t) || !vector(source) || !scalar_of(record(t).operand, to) ||
        !scalar_of(record(source).operand, from) ||
        record(source).bound != record(t).bound ||
        (op != PreprocessingOpOrPunc::Plus &&
         op != PreprocessingOpOrPunc::Minus &&
         op != PreprocessingOpOrPunc::Tilde &&
         op != PreprocessingOpOrPunc::Exclamation))
        return refuse("an operator on this vector");
    Address held;
    if (!vector_operand(operand, held))
        return false;
    uint64_t step = ::codegen::gen::scalar_size(to);
    if (x.align >= 8 && step == ::codegen::gen::scalar_size(from) &&
        unary_registers(x, op, from, record(t).bound, held))
        return true;
    for (uint64_t i = 0; i < record(t).bound; i++) {
        Value v = load_lane(held, from, i);
        if (op == PreprocessingOpOrPunc::Minus)
            v = b->negate(v);
        else if (op == PreprocessingOpOrPunc::Tilde)
            v = b->binary(::codegen::gen::Binary::Xor, v,
                          b->integer(v.type, -1), false, false);
        else if (op == PreprocessingOpOrPunc::Exclamation)
            v = lane_mask(b->compare(Compare::Eq, v, constant(from, 0), false),
                          to);
        b->store({.address = b->offset(x.at, static_cast<int64_t>(i * step)),
                  .scalar = to,
                  .align = align_at(x.align, i * step)},
                 v);
    }
    return true;
}

/* x where the i32 first_wins (0 or 1) is 1, else y */
Value Emitter::choose(Value first_wins, Value x, Value y)
{
    Value mask = first_wins;
    if (x.type == vir::Type::I64)
        mask = b->convert(mask, Scalar::U32, Scalar::I64);
    mask = b->negate(mask);
    Value differ = b->binary(::codegen::gen::Binary::Xor, x, y, false, false);
    Value kept =
        b->binary(::codegen::gen::Binary::And, differ, mask, false, false);
    return b->binary(::codegen::gen::Binary::Xor, y, kept, false, false);
}

/* [ext:clang_builtin_functions] one lane (or scalar) of
   __builtin_elementwise_min (kind 2), _max (3), _add_sat (4), _sub_sat (5)
   or _abs (8), and of the reductions (9 add, 10 max, 11 min, 12 and,
   13 or, 14 xor) */
Value Emitter::elementwise(uint8_t kind, Value x, Value y, Scalar s)
{
    using Op = ::codegen::gen::Binary;
    if (::codegen::gen::scalar_is_float(s)) {
        if (kind != 8)
            return refused("a floating-point elementwise builtin");
        /* the sign bit cleared */
        vir::Type bits = vir::Type::I64;
        int64_t magnitude = INT64_MAX;
        if (s == Scalar::F32) {
            bits = vir::Type::I32;
            magnitude = INT32_MAX;
        }
        Value v = b->binary(Op::And, b->bitcast(x, bits),
                            b->integer(bits, magnitude), false, false);
        return b->bitcast(v, ::codegen::gen::scalar_type(s));
    }
    if (s == Scalar::Ptr || s == Scalar::Bool)
        return refused("an elementwise builtin of this type");
    bool is_signed = ::codegen::gen::scalar_is_signed(s);
    uint32_t width = 8 * ::codegen::gen::scalar_size(s);
    /* the register's sign bit (a narrow lane is sign-extended) */
    int64_t sign_bit = 31;
    if (width == 64)
        sign_bit = 63;
    switch (kind) {
    case 2:
    case 11:
        return choose(b->compare(Compare::Lt, x, y, is_signed), x, y);
    case 3:
    case 10:
        return choose(b->compare(Compare::Gt, x, y, is_signed), x, y);
    case 8: {
        Value sign =
            b->binary(Op::Shr, x, b->integer(x.type, sign_bit), true, false);
        return b->binary(Op::Sub, b->binary(Op::Xor, x, sign, false, false),
                         sign, true, false);
    }
    case 19: {
        /* __builtin_elementwise_popcount: the lane's own bits */
        if (width < 32)
            x = b->binary(Op::And, x,
                          b->integer(x.type, (int64_t{1} << width) - 1), false,
                          false);
        return population(x);
    }
    case 9:
        return b->binary(Op::Add, x, y, false, false);
    case 23:
        /* __builtin_reduce_mul's product, wrapping in the lane's type */
        return b->binary(Op::Mul, x, y, false, false);
    case 12:
        return b->binary(Op::And, x, y, false, false);
    case 13:
        return b->binary(Op::Or, x, y, false, false);
    case 14:
        return b->binary(Op::Xor, x, y, false, false);
    case 4:
    case 5:
        break;
    default:
        return refused("an elementwise builtin");
    }
    Op o = Op::Add;
    if (kind == 5)
        o = Op::Sub;
    if (width < 64) {
        /* exact in 64 bits, then clamped to the type's range */
        Value widened_x = b->convert(x, s, Scalar::I64);
        Value widened_y = b->convert(y, s, Scalar::I64);
        Value wide = b->binary(o, widened_x, widened_y, true, false);
        int64_t high = (int64_t{1} << width) - 1, low = 0;
        if (is_signed) {
            high = (int64_t{1} << (width - 1)) - 1;
            low = -high - 1;
        }
        Value top = b->integer(vir::Type::I64, high);
        Value bottom = b->integer(vir::Type::I64, low);
        wide = choose(b->compare(Compare::Gt, wide, top, true), top, wide);
        wide =
            choose(b->compare(Compare::Lt, wide, bottom, true), bottom, wide);
        return b->convert(wide, Scalar::I64, s);
    }
    Value made = b->binary(o, x, y, false, false);
    if (!is_signed) {
        if (kind == 4)
            return choose(b->compare(Compare::Lt, made, x, false),
                          b->integer(made.type, -1), made);
        return choose(b->compare(Compare::Lt, x, y, false),
                      b->integer(made.type, 0), made);
    }
    /* overflow: the operands' signs agree (add) or differ (subtract) and
       the result's is not the first's */
    Value other = b->binary(Op::Xor, y, made, false, false);
    if (kind == 5)
        other = b->binary(Op::Xor, x, y, false, false);
    Value overflowed =
        b->binary(Op::And, b->binary(Op::Xor, x, made, false, false), other,
                  false, false);
    Value bound = b->binary(
        Op::Xor,
        b->binary(Op::Shr, x, b->integer(x.type, sign_bit), true, false),
        b->integer(x.type, INT64_MAX), false, false);
    return choose(b->compare(Compare::Lt, overflowed,
                             b->integer(overflowed.type, 0), true),
                  bound, made);
}

/* the builtins of a VectorShuffle node with a scalar result: the
   reductions and the elementwise ones of scalars */
Value Emitter::scalar_builtin(const SemanticNode &n, Scalar s)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    const uint8_t builtin = vector_node.builtin();
    if ((builtin >= 9 && builtin <= 14) || builtin == 23) {
        QualifiedType source = node(vector_node.left()).type;
        if (bool_vector(source))
            return bool_reduction(n, s);
        if (!vector(source))
            return refused("a reduction of this vector");
        Address held;
        if (!vector_operand(vector_node.left(), held))
            return {};
        Value made = load_lane(held, s, 0);
        for (uint64_t i = 1; made && i < record(source).bound; i++)
            made = elementwise(builtin, made, load_lane(held, s, i), s);
        if (made && (builtin == 9 || builtin == 23))
            made = b->convert(b->convert(made, s, Scalar::I64), Scalar::I64, s);
        return made;
    }
    if (builtin >= 17 && builtin <= 22 && builtin != 19 &&
        vector_node.lanes_count() <= 3) {
        /* the lane builtins of scalars */
        NodeList items = a.semantics.nodes(vector_node.lanes_first());
        std::array<Value, 3> v;
        for (uint32_t k = 0; k < vector_node.lanes_count(); k++) {
            v[k] = value(items[k]);
            if (!v[k])
                return {};
        }
        return elementwise_bits(builtin, s, v[0], v[1], v[2],
                                vector_node.lanes_count());
    }
    if (builtin == 16 && (s == Scalar::F32 || s == Scalar::F64)) {
        /* __builtin_elementwise_sqrt of a scalar */
        Value operand = value(vector_node.left());
        if (!operand)
            return {};
        return b->square_root(operand);
    }
    Stencil stencil;
    if (builtin >= 15 && r.unit.generic_stencil(n, &stencil))
        return stencil_call(n, stencil, none_value);
    if (builtin != 2 && builtin != 3 && builtin != 4 && builtin != 5 &&
        builtin != 8 && builtin != 19)
        return refused("a type-generic vector builtin");
    Value x = value(vector_node.left());
    if (!x)
        return {};
    Value y = x;
    if (builtin != 8 && builtin != 19)
        y = value(vector_node.right());
    if (!y)
        return {};
    return elementwise(builtin, x, y, s);
}

/* the lane builtins x86-64's code generator has no instruction for
   (__builtin_elementwise_fshl, fshr, bitreverse, clzg, ctzg): a scalar
   operation per lane, as LLVM expands them.  count operands: x, y, z */
Value Emitter::elementwise_bits(uint8_t kind, Scalar s, Value x, Value y,
                                Value z, uint32_t count)
{
    if (::codegen::gen::scalar_is_float(s) || s == Scalar::Ptr ||
        s == Scalar::Bool)
        return refused("an elementwise builtin of this type");
    if (kind == 20) {
        Name named = {.text = "bitreverse", .length = 10};
        return bit_operation(named, named, x, y, 1, s, s);
    }
    if (kind == 21) {
        Name named = {.text = "clzg", .length = 4};
        return bit_operation(named, named, x, y, count, s, s);
    }
    if (kind == 22) {
        Name named = {.text = "ctzg", .length = 4};
        return bit_operation(named, named, x, y, count, s, s);
    }
    /* fshl and fshr: the lane's bits, the shift taken modulo the width */
    uint32_t width = 8 * ::codegen::gen::scalar_size(s);
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    auto wide = [&](Value v) {
        return op(Binary::And, b->convert(v, s, Scalar::I64), word(mask));
    };
    Value high = wide(x), low = wide(y);
    Value by = op(Binary::And, wide(z), word(width - 1));
    Value inverse = op(Binary::Sub, word(width - 1), by);
    Value joined;
    if (kind == 17) {
        Value upper = op(Binary::Shl, high, by);
        Value halved = op(Binary::Shr, low, word(1));
        Value lower = op(Binary::Shr, halved, inverse);
        joined = op(Binary::Or, upper, lower);
    } else {
        Value lower = op(Binary::Shr, low, by);
        Value doubled = op(Binary::Shl, high, word(1));
        Value upper = op(Binary::Shl, doubled, inverse);
        joined = op(Binary::Or, lower, upper);
    }
    joined = op(Binary::And, joined, word(mask));
    Value kept = high;
    if (kind == 18)
        kept = low;
    Value moved = b->convert(b->compare(Compare::Ne, by, word(0), false),
                             Scalar::U32, Scalar::I64);
    Value m = op(Binary::Sub, word(0), moved);
    Value first_operand_2746 = op(Binary::And, joined, m);
    Value second_operand_2746 =
        op(Binary::And, kept, op(Binary::Xor, m, word(~uint64_t{0})));
    Value result = op(Binary::Or, first_operand_2746, second_operand_2746);
    return b->convert(result, Scalar::I64, s);
}

bool Emitter::elementwise_operator(uint8_t kind, Scalar s, uint64_t bytes,
                                   uint32_t &code) const
{
    uint32_t lane = ::codegen::gen::scalar_size(s);
    if (integer_vector(bytes) == vir::Type::Void ||
        ::codegen::gen::scalar_is_float(s) || lane > 2)
        return false;
    bool is_signed = ::codegen::gen::scalar_is_signed(s);
    const char *mnemonic = "";
    /* (min and max: signed words and unsigned bytes alone have an
       operator) */
    bool baseline = (lane == 2) == is_signed;
    if (kind == 2 && baseline) {
        if (lane == 2)
            mnemonic = "pminsw";
        else if (!is_signed)
            mnemonic = "pminub";
    } else if (kind == 3 && baseline) {
        if (lane == 2)
            mnemonic = "pmaxsw";
        else if (!is_signed)
            mnemonic = "pmaxub";
    } else if (kind == 4) {
        static constexpr std::array<std::array<const char *, 2>, 2> sums = {
            {{"paddusb", "paddsb"}, {"paddusw", "paddsw"}}};
        mnemonic = sums[lane - 1][static_cast<size_t>(is_signed)];
    } else if (kind == 5) {
        static constexpr std::array<std::array<const char *, 2>, 2>
            differences = {{{"psubusb", "psubsb"}, {"psubusw", "psubsw"}}};
        mnemonic = differences[lane - 1][static_cast<size_t>(is_signed)];
    }
    return *mnemonic && ::codegen::x64_operator_named(mnemonic, -1, &code);
}

/* whether each lane of the vector n is 0 or all ones whatever it is made of:
   a comparison, and the logic of such */
bool Emitter::lanes_are_masks(const SemanticNode &n) const
{
    if (!vector(n.type))
        return false;
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    if (n.kind == SemanticNode::Kind::Unary)
        return op == PreprocessingOpOrPunc::Exclamation ||
               (op == PreprocessingOpOrPunc::Tilde &&
                lanes_are_masks(
                    node(n.as<SemanticNode::Kind::Unary>().operand())));
    if (n.kind != SemanticNode::Kind::Binary)
        return false;
    if (lane_comparison(op))
        return true;
    auto binary = n.as<SemanticNode::Kind::Binary>();
    return (op == PreprocessingOpOrPunc::Ampersand ||
            op == PreprocessingOpOrPunc::Bar ||
            op == PreprocessingOpOrPunc::Caret) &&
           lanes_are_masks(node(binary.left())) &&
           lanes_are_masks(node(binary.right()));
}

/* x = the bits of first where mask's are set, else second's, in whole
   registers: (first & mask) | (second & ~mask), which VIR's passes know as one
   choice.  `chosen`: the lanes chosen by are those of `mask` that are so to
   zero.  False, with nothing built: not with the function's instructions */
bool Emitter::vector_select_registers(const Address &x, Address mask,
                                      QualifiedType mask_type,
                                      Optional<Compare> chosen, Scalar lane,
                                      const Address &first,
                                      const Address &second)
{
    uint64_t size = a.size_of_type(mask_type);
    if (r.target != vir::Target::X8664linux || size < 8 || size % 4 != 0)
        return false;
    uint64_t count = size / ::codegen::gen::scalar_size(lane);
    auto operations = lane_operations();
    if (chosen) {
        Address bits = temporary_object(mask_type);
        ::codegen::gen::LaneOperand zero;
        zero.every = constant(lane, 0);
        if (!operations.compare(lane_operand(bits), *chosen, lane, count,
                                lane_operand(mask), zero))
            return false;
        mask = bits;
    }
    ::codegen::gen::LaneOperand ones;
    ones.every = constant(lane, ~uint64_t{0});
    Address kept = temporary_object(mask_type);
    Address clear = temporary_object(mask_type);
    return operations.binary(lane_operand(kept), Binary::And, lane, count,
                             lane_operand(first), lane_operand(mask)) &&
           operations.binary(lane_operand(clear), Binary::Xor, lane, count,
                             lane_operand(mask), ones) &&
           operations.binary(lane_operand(clear), Binary::And, lane, count,
                             lane_operand(clear), lane_operand(second)) &&
           operations.binary(lane_operand(x), Binary::Or, lane, count,
                             lane_operand(kept), lane_operand(clear));
}

/* [ext:gnu_vector_size] c ? a : b lane by lane.  [impl.clang]: a lane of an
   extended vector chooses by its sign bit, of a GNU vector by being not zero */
bool Emitter::vector_select(const Address &x, QualifiedType t,
                            const SemanticNode &n)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    NodeList items = a.semantics.nodes(vector_node.lanes_first());
    QualifiedType mask_type = node(items[0]).type;
    std::array<Address, 3> from;
    for (uint32_t k = 0; k < 3; k++)
        if (!vector_operand(items[k], from[k]))
            return false;
    uint64_t size = a.size_of_type(t);
    uint64_t step = 1;
    bool by_sign = record(mask_type).kind == Type::Kind::ExtVector;
    Optional<Compare> chosen;
    /* (packed bits: each byte is its lanes' mask) */
    if (!bool_vector(mask_type)) {
        step = a.size_of_type(record(mask_type).operand);
        if (!lanes_are_masks(node(items[0]))) {
            chosen = Compare::Ne;
            if (by_sign)
                chosen = Compare::Lt;
        }
    }
    if (step > 8)
        return refuse("a conditional on a vector of __int128");
    Scalar lane = Scalar::I64;
    if (step == 1)
        lane = Scalar::I8;
    else if (step == 2)
        lane = Scalar::I16;
    else if (step == 4)
        lane = Scalar::I32;
    if (vector_select_registers(x, from[0], mask_type, chosen, lane, from[1],
                                from[2]))
        return true;
    for (uint64_t i = 0; i * step < size; i++) {
        Value mask = load_lane(from[0], lane, i);
        if (chosen)
            mask = lane_mask(
                b->compare(*chosen, mask, constant(lane, 0), by_sign), lane);
        Value first = load_lane(from[1], lane, i);
        Value second = load_lane(from[2], lane, i);
        b->store({.address = b->offset(x.at, static_cast<int64_t>(i * step)),
                  .scalar = lane,
                  .align = align_at(x.align, i * step)},
                 op(Binary::Xor, second,
                    op(Binary::And, op(Binary::Xor, first, second), mask)));
    }
    return true;
}

/* ... and with a vector result: __builtin_shufflevector (kind 0) and the
   elementwise ones */
bool Emitter::vector_builtin(const Address &x, QualifiedType t,
                             const SemanticNode &n)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    const uint8_t builtin = vector_node.builtin();
    if (builtin == vector_select_kind)
        return vector_select(x, t, n);
    Scalar s = Scalar::I64;
    Stencil stencil;
    if (builtin >= 15 && r.unit.generic_stencil(n, &stencil)) {
        if (stencil.op.kind != ::codegen::X86Operator::Kind::None)
            operator_call(n, stencil.op, x);
        else
            stencil_call(n, stencil, x);
        return !*why;
    }
    if (builtin == 15 && vector_node.lanes_count() == 3 &&
        r.target != vir::Target::X8664linux && vector(t) &&
        scalar_of(record(t).operand, s) &&
        (s == Scalar::F32 || s == Scalar::F64)) {
        /* __builtin_elementwise_fma: a fused multiply-add per lane */
        NodeList items = a.semantics.nodes(vector_node.lanes_first());
        std::array<Address, 3> from;
        for (uint32_t k = 0; k < 3; k++)
            if (!vector_operand(items[k], from[k]))
                return false;
        Address made = temporary_object(t);
        uint64_t size = ::codegen::gen::scalar_size(s);
        for (uint32_t i = 0; i < record(t).bound; i++)
            b->store(
                {.address = b->offset(made.at, static_cast<int64_t>(i * size)),
                 .scalar = s,
                 .align = align_at(made.align, i * size)},
                b->fused_multiply_add(load_lane(from[0], s, i),
                                      load_lane(from[1], s, i),
                                      load_lane(from[2], s, i)));
        copy_object(x, made, t);
        return true;
    }
    if (builtin == 16 && vector(t) && scalar_of(record(t).operand, s) &&
        (s == Scalar::F32 || s == Scalar::F64)) {
        /* __builtin_elementwise_sqrt: a square root per lane */
        Address from;
        if (!vector_operand(vector_node.left(), from))
            return false;
        Address made = temporary_object(t);
        uint64_t size = ::codegen::gen::scalar_size(s);
        for (uint32_t i = 0; i < record(t).bound; i++)
            b->store(
                {.address = b->offset(made.at, static_cast<int64_t>(i * size)),
                 .scalar = s,
                 .align = align_at(made.align, i * size)},
                b->square_root(load_lane(from, s, i)));
        copy_object(x, made, t);
        return true;
    }
    if (builtin >= 17 && builtin <= 22 && builtin != 19 && vector(t) &&
        scalar_of(record(t).operand, s)) {
        /* a scalar operation per lane */
        NodeList items = a.semantics.nodes(vector_node.lanes_first());
        std::array<Address, 3> lanes_of;
        if (vector_node.lanes_count() > 3)
            return refuse("a type-generic vector builtin");
        for (uint32_t k = 0; k < vector_node.lanes_count(); k++)
            if (!vector_operand(items[k], lanes_of[k]))
                return false;
        Address made = temporary_object(t);
        uint64_t size = ::codegen::gen::scalar_size(s);
        for (uint32_t i = 0; i < record(t).bound; i++) {
            std::array<Value, 3> v;
            for (uint32_t k = 0; k < vector_node.lanes_count(); k++)
                v[k] = load_lane(lanes_of[k], s, i);
            Value lane = elementwise_bits(builtin, s, v[0], v[1], v[2],
                                          vector_node.lanes_count());
            if (!lane)
                return false;
            b->store(
                {.address = b->offset(made.at, static_cast<int64_t>(i * size)),
                 .scalar = s,
                 .align = align_at(made.align, i * size)},
                lane);
        }
        copy_object(x, made, t);
        return true;
    }
    if (!vector(t) || !vector(node(vector_node.left()).type) ||
        !scalar_of(record(t).operand, s) ||
        (builtin != 0 && builtin != 2 && builtin != 3 && builtin != 4 &&
         builtin != 5 && builtin != 8 && builtin != 19))
        return refuse("a type-generic vector builtin");
    Address first, second;
    if (!vector_operand(vector_node.left(), first))
        return false;
    second = first;
    if (builtin != 8 && builtin != 19 &&
        !vector_operand(vector_node.right(), second))
        return false;
    uint64_t step = ::codegen::gen::scalar_size(s);
    NodeList indices;
    uint64_t lanes = record(t).bound,
             of_first = record(node(vector_node.left()).type).bound;
    if (!builtin) {
        indices = a.semantics.nodes(vector_node.lanes_first());
        lanes = vector_node.lanes_count();
    }
    /* the first operand's first lanes in order: its bytes */
    if (!builtin && lanes <= of_first) {
        uint64_t k = 0;
        while (k < lanes && node(indices[static_cast<uint32_t>(k)]).value == k)
            k++;
        if (k == lanes) {
            b->copy(x.at, x.align, first.at, first.align, lanes * step);
            return true;
        }
    }
    uint32_t code = 0;
    if (elementwise_operator(builtin, s, a.size_of_type(t), code) &&
        x.align >= 8) {
        vector_operator(x, integer_vector(a.size_of_type(t)), code, first,
                        second);
        return true;
    }
    if (x.align >= 8) {
        auto operations = lane_operations();
        auto out = lane_operand(x), l = lane_operand(first),
             m = lane_operand(second);
        const uint64_t count = record(t).bound;
        if ((builtin == 2 && operations.least(out, s, count, l, m)) ||
            (builtin == 3 && operations.greatest(out, s, count, l, m)) ||
            (builtin == 8 && operations.magnitude(out, s, count, l)))
            return true;
    }
    if (!builtin &&
        lanes <= ::codegen::gen::LaneOperations::SHUFFLE_LANES_MAX) {
        std::array<int32_t, ::codegen::gen::LaneOperations::SHUFFLE_LANES_MAX>
            from{};
        for (uint32_t i = 0; i < lanes; i++)
            from[i] = static_cast<int32_t>(
                static_cast<int64_t>(node(indices[i]).value));
        if (lane_operations().shuffle(
                lane_operand(x), static_cast<uint32_t>(step),
                static_cast<uint32_t>(lanes), from.data(), lane_operand(first),
                lane_operand(second), of_first * step))
            return true;
    }
    /* (x may be an operand's object: built apart) */
    Address made = temporary_object(t);
    for (uint32_t i = 0; i < lanes; i++) {
        Value v;
        if (builtin) {
            Value first_operand_2891 = load_lane(first, s, i);
            Value second_operand_2891 = load_lane(second, s, i);
            v = elementwise(builtin, first_operand_2891, second_operand_2891,
                            s);
        } else {
            auto index = static_cast<int64_t>(node(indices[i]).value);
            /* (-1: any value) */
            if (index < 0)
                v = constant(s, 0);
            else if (static_cast<uint64_t>(index) < of_first)
                v = load_lane(first, s, static_cast<uint64_t>(index));
            else
                v = load_lane(second, s,
                              static_cast<uint64_t>(index) - of_first);
        }
        if (!v)
            return false;
        b->store({.address = b->offset(made.at, static_cast<int64_t>(i * step)),
                  .scalar = s,
                  .align = align_at(made.align, i * step)},
                 v);
    }
    copy_object(x, made, t);
    return true;
}

} // namespace cplusplus::codegen::virbuild
