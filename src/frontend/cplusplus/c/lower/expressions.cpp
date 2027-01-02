/*
 * expressions.cpp: C's expressions as VIR (doc/PLAN-c-lowering.md).
 */
#include <algorithm>
#include <bit>
#include <bit>
#include <optional>
#include <stdint.h>

#include "frontend/lex/lex.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using Kind = AstNodeKind;

std::optional<Compare> comparison(int token)
{
    switch (token) {
    case lex::LexTokenEqualEqual:
        return Compare::Eq;
    case lex::LexTokenExclamationEqual:
        return Compare::Ne;
    case lex::LexTokenLess:
        return Compare::Lt;
    case lex::LexTokenLessEqual:
        return Compare::Le;
    case lex::LexTokenGreater:
        return Compare::Gt;
    case lex::LexTokenGreaterEqual:
        return Compare::Ge;
    default:
        return {};
    }
}

Binary operation(int token)
{
    switch (token) {
    case lex::LexTokenMinus:
        return Binary::Sub;
    case lex::LexTokenStar:
        return Binary::Mul;
    case lex::LexTokenSlash:
        return Binary::Div;
    case lex::LexTokenPercent:
        return Binary::Rem;
    case lex::LexTokenAmpersand:
        return Binary::And;
    case lex::LexTokenPipe:
        return Binary::Or;
    case lex::LexTokenCaret:
        return Binary::Xor;
    case lex::LexTokenLessLess:
        return Binary::Shl;
    case lex::LexTokenGreaterGreater:
        return Binary::Shr;
    default:
        return Binary::Add;
    }
}

bool is_shift(int token)
{
    return token == lex::LexTokenLessLess ||
           token == lex::LexTokenGreaterGreater;
}

/* the value of e, which is_only_its_value: without asking that again, which would double the work at each level of a
   nested expression */
std::optional<I128> Lowering::evaluated(Tree e) const
{
    cc::Value v{};
    if (!eval(unit, e.number(), &v) || v.kind != ValueKind::Integer)
        return {};
    return v.i;
}

/* whether e, which has a constant value, is no more than that: nothing in it is to be done, and no question in it
   has a better answer after inlining */
bool Lowering::is_only_its_value(Tree e) const
{
    switch (e.kind()) {
    case Kind::Number:
    case Kind::BitintNumber:
    case Kind::FloatNumber:
    case Kind::String:
    case Kind::Zero:
        return true;
    case Kind::Variable:
        return !is_volatile(e.type());
    case Kind::Call:
        return literals_compared(as<CallTree>(e)).has_value();
    case Kind::Cast:
        return is_only_its_value(as<CastTree>(e).operand());
    case Kind::Unary:
        return is_only_its_value(as<UnaryTree>(e).operand());
    case Kind::Address:
    case Kind::Dereference:
        return !is_volatile(e.type()) &&
               is_only_its_value(as<OperandTree>(e).operand());
    case Kind::Member:
        return !is_volatile(e.type()) &&
               is_only_its_value(as<MemberTree>(e).object());
    case Kind::Index:
        return !is_volatile(e.type()) &&
               is_only_its_value(as<IndexTree>(e).pointer()) &&
               is_only_its_value(as<IndexTree>(e).subscript());
    case Kind::Binary:
        return is_only_its_value(as<BinaryTree>(e).left()) &&
               is_only_its_value(as<BinaryTree>(e).right());
    case Kind::LogicalAnd:
    case Kind::LogicalOr: {
        /* (the right side may be one that is not evaluated) */
        const auto pair = as<PairTree>(e);
        if (!is_only_its_value(pair.left()))
            return false;
        if (is_only_its_value(pair.right()))
            return true;
        const auto left = evaluated(pair.left());
        return left && (*left != 0) == (e.kind() == Kind::LogicalOr);
    }
    case Kind::Comma:
        return is_only_its_value(as<PairTree>(e).left()) &&
               is_only_its_value(as<PairTree>(e).right());
    case Kind::Conditional: {
        const auto chosen = as<ConditionalTree>(e);
        if (!is_only_its_value(chosen.condition()))
            return false;
        const bool yes = !chosen.yes() || is_only_its_value(chosen.yes());
        const bool no = is_only_its_value(chosen.no());
        if (yes == no || !chosen.yes())
            return yes && no;
        const auto known = evaluated(chosen.condition());
        return known && (*known != 0 ? yes : no);
    }
    case Kind::Builtin: {
        const auto call = as<BuiltinTree>(e);
        const TreeList arguments = call.arguments();
        /* (those have their answer, and evaluate no argument) */
        if (call.builtin() == BuiltinId::ConstantP ||
            call.builtin() == BuiltinId::ClassifyType ||
            call.builtin() == BuiltinId::ObjectSize ||
            call.builtin() == BuiltinId::DynamicObjectSize)
            return true;
        for (uint32_t i = 0; i < arguments.size(); i++)
            if (!is_only_its_value(arguments[i]))
                return false;
        return true;
    }
    default:
        return false;
    }
}

/* C11 6.6: the value of an integer constant, or of what clang folds as one, if that is all of e */
std::optional<I128> Lowering::constant(Tree e) const
{
    if (e.kind() == Kind::Number)
        return as<NumberTree>(e).value();
    if (e.kind() == Kind::Call)
        return literals_compared(as<CallTree>(e));
    if (e.kind() == Kind::Assign || !scalar_of(e.type()))
        return {};
    cc::Value v{};
    if (eval(unit, e.number(), &v)) {
        if (v.kind != ValueKind::Integer || !is_only_its_value(e))
            return {};
        return v.i;
    }
    /* !strcmp("<", "<"), which the front end's folding does not see into */
    if (e.kind() == Kind::Unary &&
        as<UnaryTree>(e).token() == lex::LexTokenExclamation &&
        as<UnaryTree>(e).operand().kind() == Kind::Call)
        if (const auto compared = constant(as<UnaryTree>(e).operand()))
            return *compared == 0;
    return {};
}

Value Lowering::integer(I128 v, Scalar s)
{
    auto bits = static_cast<int64_t>(v);
    switch (s) {
    case Scalar::Bool:
        bits = bits != 0;
        break;
    case Scalar::I8:
        bits = static_cast<int8_t>(bits);
        break;
    case Scalar::U8:
        bits = static_cast<uint8_t>(bits);
        break;
    case Scalar::I16:
        bits = static_cast<int16_t>(bits);
        break;
    case Scalar::U16:
        bits = static_cast<uint16_t>(bits);
        break;
    case Scalar::I32:
    case Scalar::U32:
        bits = static_cast<int32_t>(bits);
        break;
    case Scalar::F32:
    case Scalar::F64:
        return b->floating(codegen::gen::scalar_type(s),
                           static_cast<double>(bits));
    case Scalar::Ptr:
        return b->convert(b->integer(vir::Type::I64, bits), Scalar::I64,
                          Scalar::Ptr);
    default:
        break;
    }
    return b->integer(codegen::gen::scalar_type(s), bits);
}

/* ---------------- lvalues ---------------- */

Place Lowering::pointed_to(Value address, AstQualifiedType t) const
{
    Place p = {.address = address,
               .align = std::max<uint32_t>(type_of(t).align, 1),
               .is_volatile = is_volatile(t),
               .tag = alias_tag(t)};
    if (auto s = scalar_of(t))
        p.scalar = *s;
    return p;
}

Place Lowering::variable(VariableTree e)
{
    const SymbolId s = e.symbol();
    const Sym &y = symbol(s);
    Place p;
    if (is_stack_pointer(s)) {
        decline("the stack pointer as an object");
        return {};
    }
    if (is_variable_array(y.ty)) {
        p = pointed_to(
            b->load({.address = local(s), .scalar = Scalar::Ptr, .align = 8}),
            e.type());
    } else if (is_local(s)) {
        p = pointed_to(local(s), e.type());
    } else {
        const SymbolId named = canonical(s);
        const Sym &definition = symbol(named);
        Value address;
        if ((definition.flags | y.flags) & AstSymbolFlagThread) {
            TlsModel asked = TlsModel::None;
            if (definition.attrs)
                asked = unit->attr[definition.attrs].tlsmodel;
            const bool defined = definition.flags & (AstSymbolFlagDefined |
                                                     AstSymbolFlagTentative);
            address = b->thread_address(
                static_cast<uint32_t>(named),
                tls_address_way(tls_model_choose(*unit->o, asked, defined)));
        } else {
            address = b->symbol_address(static_cast<uint32_t>(named));
        }
        p = pointed_to(address, e.type());
    }
    p.align = std::max(p.align, object_alignment(s));
    return p;
}

/* the alignment of what is `offset` bytes into an object of alignment `align` */
static uint32_t alignment_at(uint32_t align, uint64_t offset)
{
    if (!offset)
        return align;
    return static_cast<uint32_t>(
        std::min<uint64_t>(align, offset & (~offset + 1)));
}

Place Lowering::member(MemberTree e)
{
    Tree object = e.object();
    const Field &f = e.field();
    const Tag &record = e.record();
    const AstQualifiedType of = object.type();
    Place whole;
    switch (object.kind()) {
    case Kind::Variable:
    case Kind::Dereference:
    case Kind::Member:
    case Kind::Index:
    case Kind::CompoundLiteral:
        whole = lvalue(object);
        break;
    default:
        if (object.is_lvalue())
            whole = lvalue(object);
        else
            whole = pointed_to(this->object(object), of);
    }
    if (is_declined())
        return {};
    return field(whole, type_of(of).kind == AstTypeKind::Union, record, f);
}

/* the member f of the record at `whole` */
Place Lowering::field(const Place &whole, bool is_union, const Tag &record,
                      const Field &f)
{
    uint64_t offset = f.off / 8;
    Place p = pointed_to(Value{}, f.ty);
    p.is_volatile |= whole.is_volatile;
    /* (a union's member may be read where another was written, as clang has it) */
    if (is_union)
        p.tag = codegen::gen::AliasTag::Anything;
    if (f.bitfield) {
        /* the unit of the declared type that holds the field, or a wider one in the record; else its own bytes, in
           one unit if they can be */
        uint64_t bytes = std::max<uint64_t>(type_of(f.ty).size, 1);
        uint64_t start = 0;
        for (; bytes <= 8; bytes *= 2) {
            start = f.off / (bytes * 8) * bytes;
            if (start + bytes <= record.size &&
                f.off + f.width <= (start + bytes) * 8)
                break;
        }
        if (bytes > 8) {
            start = f.off / 8;
            bytes = (f.off % 8 + f.width + 7) / 8;
        }
        if (!f.width) {
            decline("a bit-field of this width");
            return {};
        }
        if (bytes > 8 || wide_kind(f.ty) != WideKind::None) {
            start = f.off / 8;
            bytes = 0;
        }
        offset = start;
        p.shift = static_cast<uint8_t>(f.off - start * 8);
        p.width = static_cast<uint16_t>(f.width);
        p.unit = static_cast<uint8_t>(bytes);
        p.tag = codegen::gen::AliasTag::Anything;
    }
    p.align = alignment_at(whole.align, offset);
    p.address = b->offset(whole.address, static_cast<int64_t>(offset));
    return p;
}

Place Lowering::element(IndexTree e)
{
    if (e.is_bit()) {
        decline("a bit of a vector");
        return {};
    }
    Tree subscript = e.subscript();
    Value pointer = value(e.pointer());
    if (is_declined())
        return {};
    /* (after it: a statement expression may declare what an array's length is) */
    const Stride size = stride(e.pointer().type());
    Value count = value(subscript);
    if (is_declined())
        return {};
    return pointed_to(
        moved_pointer(pointer, count, subscript.type(), size, false), e.type());
}

Place Lowering::lvalue(Tree e)
{
    if (is_declined())
        return {};
    b->location(e.location());
    switch (e.kind()) {
    case Kind::Variable:
        return variable(as<VariableTree>(e));
    case Kind::Member:
        return member(as<MemberTree>(e));
    case Kind::Index:
        return element(as<IndexTree>(e));
    case Kind::Dereference: {
        Value address = value(as<OperandTree>(e).operand());
        return pointed_to(address, e.type());
    }
    case Kind::String: {
        const uint32_t s = as<StringTree>(e).string();
        Place p =
            pointed_to(b->symbol_address(ast_reference_string(s)), e.type());
        p.align = unit->strs[s].esz;
        return p;
    }
    case Kind::Cast:
        if (as<CastTree>(e).cast() == AstCastKind::Nop)
            return lvalue(as<CastTree>(e).operand());
        if (as<CastTree>(e).cast() == AstCastKind::BitCast &&
            type_of(e.type()).kind == AstTypeKind::Array)
            return pointed_to(bit_cast(as<CastTree>(e)), e.type());
        break;
    case Kind::Comma:
        discard(as<PairTree>(e).left());
        return lvalue(as<PairTree>(e).right());
    case Kind::CompoundLiteral: {
        const auto literal = as<CompoundLiteralTree>(e);
        const SymbolId s = literal.object();
        /* (C11 6.5.2.5p5: it has the block's storage duration, and is made anew each time; C23's in a parameter's type
           has the function's) */
        const AstQualifiedType t = symbol(s).ty;
        Place p =
            pointed_to(slot(type_of(t).size, object_alignment(s)), e.type());
        p.align = std::max(p.align, object_alignment(s));
        initialize(literal.initializer(), t, p);
        return p;
    }
    default:
        if (is_object(e.type()))
            return pointed_to(object(e), e.type());
        break;
    }
    decline("this lvalue");
    return {};
}

Value Lowering::load(const Place &p)
{
    if (is_declined())
        return {};
    return b->load(p);
}

/* `v` stored at p: what p then holds, which of a bit-field is its width of bits */
Value Lowering::stored(const Place &p, Value v)
{
    b->store(p, v);
    if (!p.width || p.scalar == Scalar::Bool)
        return v;
    const uint32_t bits = codegen::gen::scalar_size(p.scalar) > 4 ? 64 : 32;
    if (p.width >= bits)
        return v;
    const Value by = b->integer(v.type, bits - p.width);
    return b->binary(Binary::Shr, b->binary(Binary::Shl, v, by, false, false),
                     by, codegen::gen::scalar_is_signed(p.scalar), false);
}

/* ---------------- values ---------------- */

Value Lowering::is_nonzero(Value v, Scalar s)
{
    return b->compare(Compare::Ne, v, integer(0, s), false);
}

/* e as the condition of a branch: an i32 that is not zero if it holds */
Value Lowering::truth(Tree e)
{
    const auto n = number_of(e.type());
    if (!n) {
        decline("a condition of this type");
        return {};
    }
    const Value v = value(e);
    if (is_declined() || (!n->is_wide() && v.type == vir::Type::I32))
        return v;
    return is_nonzero(v, *n);
}

/* the cast is 0 where its operand is and nowhere else */
bool Lowering::keeps_truth(CastTree c) const
{
    const auto from = scalar_of(c.operand().type()), to = scalar_of(c.type());
    if (!from || !to)
        return false;
    if (*to == Scalar::Bool)
        return true;
    return !codegen::gen::scalar_is_float(*from) &&
           !codegen::gen::scalar_is_float(*to) &&
           codegen::gen::scalar_size(*to) >= codegen::gen::scalar_size(*from);
}

/* to yes or no as the condition says; follows: the one of them that is placed next, which the test falls through to;
   expected: what __builtin_expect around it says */
void Lowering::branch(Tree condition, Label yes, Label no, Label follows,
                      std::optional<bool> expected)
{
    if (is_declined())
        return;
    if (auto known = constant(condition)) {
        b->branch(*known != 0 ? yes : no);
        return;
    }
    switch (condition.kind()) {
    case Kind::LogicalAnd:
    case Kind::LogicalOr: {
        const auto pair = as<PairTree>(condition);
        const Label right = b->label();
        const bool is_and = condition.kind() == Kind::LogicalAnd;
        /* (an `a && b` that holds has both; one that does not says nothing of a) */
        std::optional<bool> of_left;
        if (expected == is_and)
            of_left = expected;
        if (is_and)
            branch(pair.left(), right, no, right, of_left);
        else
            branch(pair.left(), yes, right, right, of_left);
        if (is_declined())
            return;
        b->place(right);
        branch(pair.right(), yes, no, follows, expected);
        return;
    }
    case Kind::Unary:
        if (as<UnaryTree>(condition).token() == lex::LexTokenExclamation) {
            if (expected)
                expected = !*expected;
            branch(as<UnaryTree>(condition).operand(), no, yes, follows,
                   expected);
            return;
        }
        break;
    case Kind::Cast: {
        const auto c = as<CastTree>(condition);
        if (keeps_truth(c)) {
            branch(c.operand(), yes, no, follows, expected);
            return;
        }
        break;
    }
    case Kind::Builtin: {
        const auto call = as<BuiltinTree>(condition);
        if (call.builtin() != BuiltinId::Expect)
            break;
        const auto wanted = constant(call.arguments()[1]);
        if (!wanted)
            break;
        branch(call.arguments()[0], yes, no, follows, *wanted != 0);
        return;
    }
    default:
        break;
    }
    const Value v = truth(condition);
    if (is_declined())
        return;
    if (follows.id == yes.id)
        b->branch_unless(v, no, yes, expected);
    else
        b->branch_if(v, yes, no, expected);
}

/* a value of one scalar type as another (C11 6.3) */
Value Lowering::converted(Value v, AstQualifiedType from, AstQualifiedType to)
{
    const Scalar source = scalar(from);
    const Scalar made = scalar(to);
    if (is_declined() || source == made)
        return v;
    /* 6.3.1.2: "the result is 0 if the value compares equal to 0; otherwise, the result is 1" */
    if (made == Scalar::Bool)
        return is_nonzero(v, source);
    return b->convert(v, source, made);
}

Value Lowering::cast(CastTree e)
{
    Tree operand = e.operand();
    switch (e.cast()) {
    case AstCastKind::Void:
        discard(operand);
        return b->integer(vir::Type::I32, 0);
    case AstCastKind::ArrayDecay:
        return lvalue(operand).address;
    case AstCastKind::FunctionDecay:
        if (operand.kind() == Kind::Variable) {
            const SymbolId f = canonical(as<VariableTree>(operand).symbol());
            if (symbol(f).kind == AstSymbolKind::Function)
                return b->symbol_address(static_cast<uint32_t>(f));
            break;
        }
        if (operand.kind() == Kind::Dereference)
            return value(as<OperandTree>(operand).operand());
        break;
    case AstCastKind::Nop:
    case AstCastKind::Integer:
    case AstCastKind::Bool:
    case AstCastKind::IntegerToFloat:
    case AstCastKind::FloatToInteger:
    case AstCastKind::FloatToFloat:
    case AstCastKind::PointerToInteger:
    case AstCastKind::IntegerToPointer:
    case AstCastKind::PointerToPointer:
    case AstCastKind::NullPointer: {
        const auto from = number_of(operand.type()), to = number_of(e.type());
        if (!from || !to)
            break;
        const Value v = value(operand);
        if (is_declined())
            return v;
        return converted(v, *from, *to);
    }
    /* (a vector's value is where it is) */
    case AstCastKind::VectorAddress:
        return object(operand);
    case AstCastKind::VectorBits:
    case AstCastKind::BitCast:
        return bit_cast(e);
    default:
        break;
    }
    decline("this conversion");
    return {};
}

Value Lowering::unary(UnaryTree e)
{
    Tree operand = e.operand();
    if (wide_kind(operand.type()) != WideKind::None &&
        e.token() == lex::LexTokenExclamation) {
        const Value v = truth(operand);
        if (is_declined())
            return v;
        return b->opposite(v);
    }
    const Scalar s = scalar(operand.type());
    const Value v = value(operand);
    if (is_declined())
        return v;
    switch (e.token()) {
    case lex::LexTokenPlus:
        return v;
    case lex::LexTokenMinus:
        return b->negate(v);
    case lex::LexTokenTilde:
        return b->binary(Binary::Xor, v, b->integer(v.type, -1), false, false);
    case lex::LexTokenExclamation:
        if (v.type == vir::Type::I32)
            return b->opposite(v);
        return b->compare(Compare::Eq, v, integer(0, s), false);
    default:
        decline("this unary operator");
        return v;
    }
}

Value Lowering::arithmetic(int token, Scalar s, Value x, Value y)
{
    const bool is_signed = codegen::gen::scalar_is_signed(s);
    if (operation(token) == Binary::Mul && !codegen::gen::scalar_is_float(s)) {
        /* x * 2^k is a shift, whose promise not to wrap is the same but where 2^k is the sign bit */
        uint64_t factor = 0;
        if (b->constant_bits(x, factor))
            std::swap(x, y);
        if (b->constant_bits(y, factor) && factor > 1 &&
            std::has_single_bit(factor) &&
            factor < uint64_t{1} << (8 * vir::type_size(x.type) - 1))
            return b->shift_left(
                x, static_cast<uint32_t>(std::countr_zero(factor)), is_signed);
    }
    return b->binary(operation(token), x, y, is_signed, is_signed);
}

/* C11 6.5p8: whether e is a product that a sum of it may be contracted with, or that negated */
bool Lowering::is_product(Tree e) const
{
    if (!contracts)
        return false;
    if (e.kind() == Kind::Unary &&
        as<UnaryTree>(e).token() == lex::LexTokenMinus)
        e = as<UnaryTree>(e).operand();
    /* (a constant one is rounded on its own) */
    cc::Value v{};
    return e.kind() == Kind::Binary &&
           as<BinaryTree>(e).token() == lex::LexTokenStar &&
           !eval(unit, e.number(), &v);
}

/* x op y, of which a product may be made with the sum */
Value Lowering::sum_or_other(int token, Scalar s, Value x, bool x_is_product,
                             Value y, bool y_is_product)
{
    const Binary op = operation(token);
    if (codegen::gen::scalar_is_float(s) &&
        (op == Binary::Add || op == Binary::Sub))
        if (const auto fused = b->fused_with_product(
                op == Binary::Sub, x, x_is_product, y, y_is_product))
            return *fused;
    return arithmetic(token, s, x, y);
}

/* pointer + count * size, or - */
Value Lowering::moved_pointer(Value pointer, Value count,
                              AstQualifiedType of_count, const Stride &by,
                              bool back)
{
    const auto n = number_of(of_count);
    if (!n)
        decline("an index of this type");
    if (is_declined())
        return pointer;
    count = converted(count, *n, {.scalar = Scalar::I64});
    uint64_t known = 0;
    if (!by.counted.id && b->constant_bits(count, known)) {
        auto bytes =
            static_cast<int64_t>(known * static_cast<uint64_t>(by.bytes));
        if (back)
            bytes = static_cast<int64_t>(0 - static_cast<uint64_t>(bytes));
        return b->offset(pointer, bytes);
    }
    /* (C11 6.5.6p8: the sum is in the object, so nothing wraps) */
    if (by.bytes != 1)
        count = b->binary(Binary::Mul, count, counted(by), true,
                          !unit->o->pointers_wrap);
    if (back)
        count = b->binary(Binary::Sub, b->integer(vir::Type::I64, 0), count,
                          true, !unit->o->pointers_wrap);
    return b->offset(pointer, count);
}

Value Lowering::binary(BinaryTree e)
{
    Tree left = e.left();
    Tree right = e.right();
    if (const auto l = number_of(left.type()), r = number_of(right.type());
        l && r && (l->is_wide() || r->is_wide() || l->width || r->width) &&
        l->scalar != Scalar::Ptr && r->scalar != Scalar::Ptr)
        return wide_binary(e, *l, *r);
    /* (a wide one is then an index) */
    const Scalar s = is_object(left.type()) ? Scalar::I64 : scalar(left.type());
    const Scalar t =
        is_object(right.type()) ? Scalar::I64 : scalar(right.type());
    if (is_declined())
        return {};
    const uint32_t before = b->position();
    const Value x = value(left);
    if (is_declined())
        return {};
    /* (x != x, the question whether x is a NaN, reads x once) */
    const bool is_same =
        comparison(e.token()) && left.kind() == Kind::Variable &&
        right.kind() == Kind::Variable &&
        as<VariableTree>(left).symbol() == as<VariableTree>(right).symbol() &&
        !is_volatile(left.type());
    Value y = is_same ? x : value(right);
    if (is_declined())
        return {};
    if (const auto how = comparison(e.token())) {
        if (s != t) {
            decline("a comparison of two types");
            return {};
        }
        return b->compare(*how, x, y, codegen::gen::scalar_is_signed(s));
    }
    if (s == Scalar::Ptr && t == Scalar::Ptr) {
        /* C11 6.5.6p9: "the result is the difference of the subscripts" */
        const Stride size = stride(left.type());
        Value made = b->difference(x, y);
        if (is_declined())
            return {};
        if (size.bytes != 1)
            made = b->exact_quotient(made, counted(size));
        /* (ptrdiff_t has 32 bits on wasm32) */
        return b->convert(made, Scalar::I64, scalar(e.type()));
    }
    const bool back = e.token() == lex::LexTokenMinus;
    if (s == Scalar::Ptr)
        return moved_pointer(x, y, right.type(), stride(left.type()), back);
    if (t == Scalar::Ptr)
        return moved_pointer(y, x, left.type(), stride(right.type()), false);
    if (is_shift(e.token())) {
        Scalar count = Scalar::I32;
        if (x.type == vir::Type::I64)
            count = Scalar::I64;
        y = b->convert(y, t, count);
    } else if (x.type != y.type) {
        decline("operands of two types");
        return {};
    }
    const Value made =
        sum_or_other(e.token(), s, x, is_product(left), y, is_product(right));
    /* (0 times what is read) */
    uint64_t known = 1;
    if (e.token() == lex::LexTokenStar && b->constant_bits(made, known) &&
        !known)
        b->forget(before);
    return made;
}

/* C11 6.3.1.8: the type that `x op= y` is computed in */
Scalar common_scalar(Scalar x, Scalar y)
{
    if (x == Scalar::F64 || y == Scalar::F64)
        return Scalar::F64;
    if (x == Scalar::F32 || y == Scalar::F32)
        return Scalar::F32;
    if (codegen::gen::scalar_size(x) < 4)
        x = Scalar::I32;
    if (codegen::gen::scalar_size(y) < 4)
        y = Scalar::I32;
    if (codegen::gen::scalar_size(x) != codegen::gen::scalar_size(y))
        return codegen::gen::scalar_size(x) > codegen::gen::scalar_size(y) ? x
                                                                           : y;
    if (codegen::gen::scalar_is_signed(x))
        return y;
    return x;
}

Value Lowering::assignment(AssignTree e, bool is_used)
{
    Tree left = e.left();
    Tree right = e.right();
    note_written(left);
    const AstQualifiedType t = left.type();
    if (is_atomic(t))
        return atomic_assignment(e);
    if (e.is_compound())
        if (const auto l = number_of(t), r = number_of(right.type());
            l && r && l->scalar != Scalar::Ptr &&
            (l->is_wide() || r->is_wide() || l->width || r->width))
            return wide_compound(e, *l, *r);
    if (is_vector(t) && e.is_compound())
        return vector_compound(e);
    if (!scalar_of(t)) {
        if (!is_object(t) || e.is_compound()) {
            decline("an assignment of this type");
            return {};
        }
        const Place from = pointed_to(object(right), right.type());
        const Place to = lvalue(left);
        if (is_declined())
            return {};
        if (const auto n = number_of(t))
            return wide_stored(to, from.address, *n);
        copy_object(to, {.address = from.address, .align = from.align}, t);
        if (to.is_volatile || (is_vector(t) && to.align < type_of(t).align))
            return aligned_object(
                {.address = from.address, .align = from.align}, t);
        return to.address;
    }
    const Scalar s = scalar(t);
    /* (as clang: the right side, then the left's address and value) */
    Value v = value(right);
    if (left.kind() == Kind::Index && as<IndexTree>(left).is_bit()) {
        const BitLane to = bit_lane(as<IndexTree>(left));
        if (!is_declined() && e.is_compound())
            v = compound(e, s, 0, load_bit(to), v);
        if (!is_declined())
            store_bit(to, v);
        return v;
    }
    if (left.kind() == Kind::Variable &&
        is_stack_pointer(as<VariableTree>(left).symbol())) {
        if (e.is_compound())
            v = compound(e, s, 0, value(left), v);
        if (!is_declined())
            b->stack_restore(b->convert(v, s, Scalar::Ptr));
        return v;
    }
    const Place to = lvalue(left);
    if (is_declined())
        return {};
    if (e.is_compound()) {
        v = compound(e, s, to.width, b->load(to), v);
        if (is_declined())
            return {};
    }
    if (!is_used) {
        b->store(to, v);
        return v;
    }
    return stored(to, v);
}

Value Lowering::compound(AssignTree e, Scalar s, uint32_t bits, Value old,
                         Value v)
{
    const Tree right = e.right();
    const Scalar from = s == Scalar::Ptr ? Scalar::I64 : scalar(right.type());
    if (is_declined())
        return {};
    if (s == from && codegen::gen::scalar_is_float(s)) {
        v = sum_or_other(e.token(), s, old, false, v, is_product(right));
    } else if (s == Scalar::Ptr) {
        v = moved_pointer(old, v, right.type(), stride(e.left().type()),
                          e.token() == lex::LexTokenMinus);
    } else {
        Scalar in = common_scalar(s, from);
        /* C11 6.5.7p3: a shift is in the promoted left operand's type */
        if (is_shift(e.token()))
            in = common_scalar(s, Scalar::I32);
        /* (a bit-field of fewer bits than int is promoted to int: unsigned overflow is not seen in them) */
        if (bits && bits < 32 && codegen::gen::scalar_size(s) <= 4)
            in = is_shift(e.token()) ? Scalar::I32
                                     : common_scalar(Scalar::I32, from);
        Scalar count = in;
        if (is_shift(e.token()) && codegen::gen::scalar_size(in) == 8)
            count = Scalar::I64;
        else if (is_shift(e.token()))
            count = Scalar::I32;
        v = b->convert(v, from, count);
        v = arithmetic(e.token(), in, b->convert(old, s, in), v);
        if (s == Scalar::Bool)
            v = is_nonzero(v, in);
        else
            v = b->convert(v, in, s);
    }
    return v;
}

/* an object's bytes as another type's (__builtin_bit_cast, a vector's as a scalar), or at the start of a union or a
   vector: GNU's cast to it */
Value Lowering::bit_cast(CastTree e)
{
    const Tree operand = e.operand();
    const AstQualifiedType from = operand.type(), t = e.type();
    Place held = {.align = std::max<uint32_t>(type_of(from).align, 1)};
    if (type_of(from).kind == AstTypeKind::Array) {
        held = lvalue(operand);
    } else if (is_object(from)) {
        held.address = object(operand);
    } else if (!is_declined()) {
        /* (one that is read as another type is as large as both) */
        held.align = std::max(held.align, type_of(t).align);
        const uint64_t size = std::max(type_of(from).size, type_of(t).size);
        const uint32_t align = held.align;
        held = pointed_to(slot(size, align), from);
        held.align = align;
        if (size > type_of(from).size)
            b->fill(held.address, held.align, 0, size);
        initialize_parts(operand, from, held, InitializedAs::Whole);
    }
    if (is_declined())
        return {};
    held.is_volatile = false;
    held.tag = codegen::gen::AliasTag::Anything;
    if (const auto s = scalar_of(t)) {
        held.scalar = *s;
        return b->load(held);
    }
    if (type_of(t).kind == AstTypeKind::Array) {
        const Value whole = slot(type_of(t).size, type_of(t).align);
        b->copy(whole, type_of(t).align, held.address, held.align,
                std::min(type_of(from).size, type_of(t).size));
        return whole;
    }
    if (!is_object(t)) {
        decline("a cast of the bits of this type");
        return {};
    }
    if (type_of(from).size < type_of(t).size && is_object(from)) {
        const Value whole = slot(type_of(t).size, type_of(t).align);
        b->fill(whole, type_of(t).align, 0, type_of(t).size);
        b->copy(whole, type_of(t).align, held.address, held.align,
                type_of(from).size);
        return whole;
    }
    return aligned_object(held, t);
}

Value Lowering::incremented(Value old, AstQualifiedType t, bool back)
{
    const Number n = number_of(t).value_or(Number{});
    const Scalar s = n.scalar;
    Value made;
    if (s == Scalar::Ptr) {
        made = moved_pointer(old, b->integer(vir::Type::I64, 1),
                             unit->t_ptrdiff, stride(t), back);
    } else if (s == Scalar::Bool) {
        /* (6.5.3.1p2: E += 1, which is true; E -= 1 is !E) */
        made = b->integer(vir::Type::I32, 1);
        if (back)
            made = b->compare(Compare::Eq, old, integer(0, s), false);
    } else if (codegen::gen::scalar_is_float(s)) {
        made = b->binary(back ? Binary::Sub : Binary::Add, old,
                         b->floating(old.type, 1), false, false);
    } else {
        const Scalar in = common_scalar(s, Scalar::I32);
        made = b->binary(back ? Binary::Sub : Binary::Add, old,
                         b->integer(old.type, 1),
                         codegen::gen::scalar_is_signed(in),
                         codegen::gen::scalar_is_signed(in));
        made = extended(b->convert(made, in, s), n);
    }
    return made;
}

Value Lowering::increment(OperandTree e, bool is_used)
{
    Tree operand = e.operand();
    note_written(operand);
    const AstQualifiedType t = operand.type();
    if (is_atomic(t))
        return atomic_increment(e);
    const Number n = number_of(t).value_or(Number{});
    if (n.is_wide())
        return wide_increment(e, n);
    (void)scalar(t);
    if (is_declined())
        return {};
    const bool back =
        e.kind() == Kind::PreDecrement || e.kind() == Kind::PostDecrement;
    const Place p = lvalue(operand);
    if (is_declined())
        return {};
    const Value old = extended(b->load(p), n);
    const Value made = incremented(old, t, back);
    if (is_declined())
        return {};
    if (e.kind() == Kind::PostIncrement || e.kind() == Kind::PostDecrement) {
        b->store(p, made);
        return old;
    }
    if (!is_used) {
        b->store(p, made);
        return made;
    }
    return stored(p, made);
}

/* c ? x : y, of a scalar or void; also [ext:gnu_conditional_omitted] c ?: y */
Value Lowering::conditional(ConditionalTree e)
{
    Tree yes = e.yes();
    Tree no = e.no();
    const bool is_void = type_of(e.type()).kind == AstTypeKind::Void;
    Scalar s = Scalar::I32;
    if (!is_void)
        s = scalar(e.type());
    if (is_declined())
        return {};
    if (auto known = constant(e.condition()); known && yes) {
        const Tree left_out = *known != 0 ? no : yes;
        if (!is_entered(left_out)) {
            const Tree chosen = *known != 0 ? yes : no;
            if (!is_void)
                return value(chosen);
            discard(chosen);
            return b->integer(vir::Type::I32, 0);
        }
    }
    Place result = {.scalar = s, .align = codegen::gen::scalar_size(s)};
    if (!is_void)
        result.address = slot(codegen::gen::scalar_size(s), result.align);
    const Label at_yes = b->label(), at_no = b->label(), done = b->label();
    if (!yes) {
        const Value tested = value(e.condition());
        const Scalar from = scalar(e.condition().type());
        if (is_declined())
            return {};
        if (is_void) {
            b->branch_if(is_nonzero(tested, from), done, at_no);
        } else if (from != s) {
            decline("?: without its second operand, of two types");
            return {};
        } else {
            b->store(result, tested);
            b->branch_if(is_nonzero(tested, from), done, at_no);
        }
    } else {
        branch(e.condition(), at_yes, at_no, at_yes);
        if (is_declined())
            return {};
        b->place(at_yes);
        if (is_void)
            discard(yes);
        else if (const Value v = value(yes); !is_declined())
            b->store(result, v);
        if (is_declined())
            return {};
        b->branch(done);
    }
    b->place(at_no);
    if (is_void)
        discard(no);
    else if (const Value v = value(no); !is_declined())
        b->store(result, v);
    if (is_declined())
        return {};
    b->branch(done);
    b->place(done);
    if (is_void)
        return b->integer(vir::Type::I32, 0);
    return b->load(result);
}

Value Lowering::value(Tree e)
{
    if (is_declined())
        return {};
    if (is_object(e.type()))
        return object(e);
    b->location(e.location());
    const Value v = scalar_value(e);
    if (!bit_precise_width(type_of(e.type())) || is_declined())
        return v;
    return extended(v, *number_of(e.type()));
}

Value Lowering::scalar_value(Tree e)
{
    switch (e.kind()) {
    case Kind::Number: {
        const Scalar s = scalar(e.type());
        if (is_declined())
            return {};
        return integer(as<NumberTree>(e).value(), s);
    }
    case Kind::FloatNumber: {
        const Scalar s = scalar(e.type());
        if (is_declined() || !codegen::gen::scalar_is_float(s))
            break;
        return b->floating(codegen::gen::scalar_type(s),
                           as<FloatNumberTree>(e).value());
    }
    case Kind::Zero: {
        const Scalar s = scalar(e.type());
        if (is_declined())
            return {};
        return integer(0, s);
    }
    case Kind::Variable:
        if (is_stack_pointer(as<VariableTree>(e).symbol()))
            return b->convert(b->stack_save(), Scalar::Ptr,
                              scalar_of(e.type()).value_or(Scalar::Ptr));
        [[fallthrough]];
    case Kind::Member:
    case Kind::Index:
    case Kind::Dereference:
    case Kind::CompoundLiteral:
        if (!scalar_of(e.type()))
            break;
        if (e.kind() == Kind::Index && as<IndexTree>(e).is_bit()) {
            const BitLane lane = bit_lane(as<IndexTree>(e));
            if (is_declined())
                return {};
            return load_bit(lane);
        }
        if (is_atomic(e.type()))
            return atomic_read(lvalue(e), e.type());
        return load(lvalue(e));
    case Kind::SizeofVla:
        return size_of(as<SizeofTree>(e));
    case Kind::LabelAddress:
        return b->symbol_address(codegen::gen::label_reference(
            static_cast<uint32_t>(as<GotoTree>(e).label())));
    case Kind::Address: {
        Tree operand = as<OperandTree>(e).operand();
        if (operand.kind() == Kind::LabelAddress)
            return value(operand);
        if (type_of(operand.type()).kind == AstTypeKind::Function) {
            if (operand.kind() != Kind::Variable)
                break;
            return b->symbol_address(static_cast<uint32_t>(
                canonical(as<VariableTree>(operand).symbol())));
        }
        return lvalue(operand).address;
    }
    case Kind::Cast:
        return cast(as<CastTree>(e));
    case Kind::Unary:
        return unary(as<UnaryTree>(e));
    case Kind::Binary:
        return binary(as<BinaryTree>(e));
    case Kind::Assign:
        return assignment(as<AssignTree>(e), true);
    case Kind::PreIncrement:
    case Kind::PreDecrement:
    case Kind::PostIncrement:
    case Kind::PostDecrement:
        return increment(as<OperandTree>(e), true);
    case Kind::Conditional:
        return conditional(as<ConditionalTree>(e));
    case Kind::Comma: {
        const auto comma = as<CommaTree>(e);
        if (comma.is_absolute() && comma.left().kind() == Kind::Assign) {
            const Value v = value(as<AssignTree>(comma.left()).right());
            if (is_declined())
                return {};
            return b->absolute(v);
        }
        discard(comma.left());
        return value(comma.right());
    }
    case Kind::LogicalAnd:
    case Kind::LogicalOr: {
        const Place result = {
            .address = slot(4, 4), .scalar = Scalar::I32, .align = 4};
        const Label yes = b->label(), no = b->label(), done = b->label();
        branch(e, yes, no, yes);
        if (is_declined())
            return {};
        b->place(yes);
        b->store(result, b->integer(vir::Type::I32, 1));
        b->branch(done);
        b->place(no);
        b->store(result, b->integer(vir::Type::I32, 0));
        b->branch(done);
        b->place(done);
        return b->load(result);
    }
    case Kind::Call:
        return call(as<CallTree>(e));
    case Kind::Builtin:
        return builtin(as<BuiltinTree>(e));
    case Kind::VaArg:
        return variadic_argument(as<OperandTree>(e));
    case Kind::StatementExpression:
        return statement_expression(as<OperandTree>(e));
    default:
        break;
    }
    decline("this expression");
    return {};
}

/* the address of an object that has the value of e, a record or of a wide type */
Value Lowering::object(Tree e)
{
    if (is_declined())
        return {};
    b->location(e.location());
    const Number n = number_of(e.type()).value_or(Number{});
    switch (e.kind()) {
    case Kind::Variable:
    case Kind::Member:
    case Kind::Index:
    case Kind::Dereference:
    case Kind::CompoundLiteral: {
        const Place p = lvalue(e);
        if (is_declined())
            return {};
        if (is_atomic(e.type()))
            return atomic_read(p, e.type());
        if (n.is_wide())
            return wide_load(p, n);
        if (is_vector(e.type()) || p.is_volatile)
            return aligned_object(p, e.type());
        return p.address;
    }
    case Kind::Cast:
        if (as<CastTree>(e).cast() == AstCastKind::Nop && !n.is_wide()) {
            const Tree operand = as<CastTree>(e).operand();
            const Value v = object(operand);
            if (is_declined() || !is_vector(e.type()))
                return v;
            return aligned_object(
                {.address = v, .align = type_of(operand.type()).align},
                e.type());
        }
        if (as<CastTree>(e).cast() == AstCastKind::BitCast ||
            as<CastTree>(e).cast() == AstCastKind::VectorBits ||
            as<CastTree>(e).cast() == AstCastKind::Union)
            return bit_cast(as<CastTree>(e));
        if (is_vector(e.type()))
            return vector_cast(as<CastTree>(e));
        break;
    case Kind::Unary:
        if (is_vector(e.type()))
            return vector_unary(as<UnaryTree>(e));
        break;
    case Kind::Binary:
        if (is_vector(e.type()))
            return vector_binary(as<BinaryTree>(e));
        break;
    case Kind::Builtin:
        if (!n.is_wide())
            return builtin(as<BuiltinTree>(e));
        break;
    case Kind::Assign:
        return assignment(as<AssignTree>(e), true);
    case Kind::Comma:
        discard(as<PairTree>(e).left());
        return object(as<PairTree>(e).right());
    case Kind::Call:
        return extend_object(call(as<CallTree>(e)), n);
    case Kind::VaArg:
        return extend_object(variadic_argument(as<OperandTree>(e)), n);
    case Kind::PreIncrement:
    case Kind::PreDecrement:
    case Kind::PostIncrement:
    case Kind::PostDecrement:
        return increment(as<OperandTree>(e), true);
    case Kind::StatementExpression:
        return statement_expression(as<OperandTree>(e));
    case Kind::Complex: {
        const Tag &record = unit->types.tags[type_of(e.type()).aux];
        const Place made = pointed_to(record_slot(e.type()), e.type());
        const auto parts = as<PairTree>(e);
        initialize_parts(parts.left(), record.f[0].ty,
                         field(made, false, record, record.f[0]),
                         InitializedAs::Whole);
        if (is_declined())
            return {};
        initialize_parts(parts.right(), record.f[1].ty,
                         field(made, false, record, record.f[1]),
                         InitializedAs::Whole);
        return made.address;
    }
    case Kind::Conditional: {
        const auto chosen = as<ConditionalTree>(e);
        const Ctype &t = type_of(e.type());
        const Value made = record_slot(e.type());
        const Label yes = b->label(), no = b->label(), done = b->label();
        Value x;
        if (chosen.yes()) {
            branch(chosen.condition(), yes, no, yes);
        } else {
            x = object(chosen.condition());
            if (is_declined())
                return {};
            b->branch_if(is_nonzero(x, n), yes, no);
        }
        if (is_declined())
            return {};
        b->place(yes);
        if (chosen.yes())
            x = object(chosen.yes());
        if (is_declined())
            return {};
        const Place to = {.address = made, .align = t.align};
        const Tree first = chosen.yes() ? chosen.yes() : chosen.condition();
        copy_object(to, {.address = x, .align = type_of(first.type()).align},
                    e.type());
        b->branch(done);
        b->place(no);
        const Value y = object(chosen.no());
        if (is_declined())
            return {};
        copy_object(to,
                    {.address = y, .align = type_of(chosen.no().type()).align},
                    e.type());
        b->branch(done);
        b->place(done);
        return made;
    }
    default:
        break;
    }
    if (n.is_wide())
        if (const auto made = wide_value(e, n))
            return *made;
    decline("this record");
    return {};
}

/* e for its side effects */
void Lowering::discard(Tree e)
{
    if (is_declined())
        return;
    b->location(e.location());
    switch (e.kind()) {
    case Kind::Number:
    case Kind::BitintNumber:
    case Kind::FloatNumber:
    case Kind::String:
    case Kind::Zero:
        return;
    case Kind::Assign:
        (void)assignment(as<AssignTree>(e), false);
        return;
    case Kind::PreIncrement:
    case Kind::PreDecrement:
    case Kind::PostIncrement:
    case Kind::PostDecrement:
        (void)increment(as<OperandTree>(e), false);
        return;
    case Kind::Comma:
        discard(as<PairTree>(e).left());
        discard(as<PairTree>(e).right());
        return;
    case Kind::Cast:
        if (as<CastTree>(e).cast() == AstCastKind::Void ||
            as<CastTree>(e).cast() == AstCastKind::Nop) {
            discard(as<CastTree>(e).operand());
            return;
        }
        break;
    case Kind::LogicalAnd:
    case Kind::LogicalOr: {
        const auto pair = as<PairTree>(e);
        const Label right = b->label(), done = b->label();
        if (e.kind() == Kind::LogicalAnd)
            branch(pair.left(), right, done, right);
        else
            branch(pair.left(), done, right, right);
        if (is_declined())
            return;
        b->place(right);
        discard(pair.right());
        if (is_declined())
            return;
        b->branch(done);
        b->place(done);
        return;
    }
    case Kind::Variable:
    case Kind::Member:
    case Kind::Index:
    case Kind::Dereference: {
        const Place p = lvalue(e);
        if (!is_declined() && is_atomic(e.type()) &&
            (scalar_of(e.type()) || is_object(e.type()))) {
            (void)atomic_read(p, e.type());
            return;
        }
        if (is_declined() || !p.is_volatile)
            return;
        if (const auto n = number_of(e.type()); n && n->is_wide()) {
            (void)wide_load(p, *n);
            return;
        }
        if (!scalar_of(e.type())) {
            if (is_object(e.type()))
                (void)aligned_object(p, e.type());
            return;
        }
        (void)b->load(p);
        return;
    }
    default:
        break;
    }
    (void)value(e);
}

/* [ext:gnu_statement_expressions]: the value of the last statement */
Value Lowering::statement_expression(OperandTree e)
{
    const auto body = as<BlockTree>(e.operand());
    const TreeList statements = body.statements();
    const uint32_t outer = innermost;
    Value last = b->integer(vir::Type::I32, 0);
    /* (the slots of its variables stay its own: what it gives is used in the expression around it) */
    for (uint32_t i = 0; i < statements.size() && !is_declined(); i++) {
        const Tree s = statements[i];
        if (i + 1 == statements.size() && s.kind() == Kind::Expression &&
            type_of(e.type()).kind != AstTypeKind::Void)
            last = value(as<ValueTree>(s).value());
        else
            statement(s);
    }
    if (innermost != outer && is_object(e.type()) && !b->is_terminated() &&
        !is_declined()) {
        /* (the value is from before the cleanups) */
        const Value kept = record_slot(e.type());
        const uint32_t align = type_of(e.type()).align;
        copy_object({.address = kept, .align = align},
                    {.address = last, .align = align}, e.type());
        last = kept;
    }
    if (!is_declined())
        close_scopes(outer);
    return last;
}

/* ---------------- initializers ---------------- */

void Lowering::initialize(Tree from, AstQualifiedType t, const Place &to)
{
    if (is_declined())
        return;
    const Kind kind = from.kind();
    const Ctype &type = type_of(t);
    bool is_rewritten = false;
    if (kind == Kind::Initializer && type.kind == AstTypeKind::Vector &&
        !to.is_volatile && !is_volatile(t)) {
        vector_list(as<InitializerTree>(from), t, to, false);
        return;
    }
    if (kind == Kind::Initializer || kind == Kind::Zero ||
        (kind == Kind::String && type.kind == AstTypeKind::Array)) {
        is_rewritten = to.is_volatile || is_volatile(t);
        if (kind != Kind::String ||
            uint64_t{unit->strs[as<StringTree>(from).string()].n} *
                    unit->strs[as<StringTree>(from).string()].esz <
                type.size)
            b->fill(to.address, to.align, 0, type.size);
    }
    if (!is_rewritten) {
        initialize_parts(from, t, to, InitializedAs::Whole);
        return;
    }
    Place plain = to;
    plain.is_volatile = false;
    initialize_parts(from, t, plain, InitializedAs::Rewritten);
    b->write_volatile(to.address, to.align, type.size);
}

void Lowering::initialize_parts(Tree from, AstQualifiedType t, const Place &to,
                                InitializedAs how)
{
    if (is_declined() || !from || from.kind() == Kind::Zero)
        return;
    const Ctype &type = type_of(t);
    /* (an _Atomic object has padding that its value has not: zero, as what is compared and exchanged) */
    if (is_atomic(t) && type_of(value_type(t)).size < type.size) {
        b->fill(to.address, to.align, 0, type.size);
        initialize_parts(from, value_type(t), to, how);
        return;
    }
    if (from.kind() == Kind::Initializer) {
        const auto list = as<InitializerTree>(from);
        InitializedAs part = how;
        if (how == InitializedAs::Whole)
            part = InitializedAs::Part;
        if (list.of() == InitializerTree::Of::Array) {
            if (type.kind != AstTypeKind::Array) {
                vector_list(list, t, to, how != InitializedAs::Whole);
                return;
            }
            const uint64_t size = type_of(type.base).size;
            for (uint32_t i = 0; i < list.size() && !is_declined(); i++) {
                const auto of = list.elements(i);
                for (uint64_t at = of.first; at <= of.last && !is_declined();
                     at++) {
                    Place p = pointed_to(
                        b->offset(to.address, static_cast<int64_t>(at * size)),
                        type.base);
                    p.align = alignment_at(to.align, at * size);
                    p.is_volatile =
                        p.is_volatile && part != InitializedAs::Rewritten;
                    initialize_parts(of.value, type.base, p, part);
                }
            }
            return;
        }
        const Tag &record = unit->types.tags[type.aux];
        for (uint32_t i = 0;
             i < list.size() && i < record.nfield && !is_declined(); i++) {
            if (list.of() == InitializerTree::Of::Union &&
                i != list.union_field())
                continue;
            const Tree v = list.field_value(i);
            const Field &f = record.f[i];
            if (!v)
                continue;
            Place p = field(to, type.kind == AstTypeKind::Union, record, f);
            p.is_volatile = p.is_volatile && part != InitializedAs::Rewritten;
            initialize_parts(v, f.ty, p, part);
        }
        return;
    }
    if (from.kind() == Kind::String && type.kind == AstTypeKind::Array) {
        const Cstr &s = unit->strs[as<StringTree>(from).string()];
        const uint64_t bytes =
            std::min<uint64_t>(uint64_t{s.n} * s.esz, type.size);
        b->copy(to.address, to.align,
                b->symbol_address(
                    ast_reference_string(as<StringTree>(from).string())),
                s.esz, bytes);
        return;
    }
    if (scalar_of(t)) {
        const Value v = value(from);
        /* (a part of what is zero already) */
        uint64_t bits = 1;
        if (how != InitializedAs::Whole && !is_declined() &&
            b->constant_bits(v, bits) && !bits)
            return;
        if (!is_declined())
            b->store(to, v);
        return;
    }
    /* [ext:gnu_compound_literals] of an array */
    if (type.kind == AstTypeKind::Array) {
        const Place other = lvalue(from);
        if (!is_declined())
            b->copy(to.address, to.align, other.address, other.align,
                    std::min(type.size, type_of(from.type()).size));
        return;
    }
    if (!is_object(t)) {
        decline("an initializer of this type");
        return;
    }
    /* (as clang: a call makes its result in the variable) */
    if (from.kind() == Kind::Call && is_record(t) && !to.is_volatile &&
        to.align >= type.align) {
        (void)call(as<CallTree>(from), to.address);
        return;
    }
    const Value made = object(from);
    if (is_declined())
        return;
    if (const auto n = number_of(t)) {
        wide_copy(to, {.address = made, .align = type.align}, *n);
        return;
    }
    copy_object(to, {.address = made, .align = type_of(from.type()).align}, t);
}

} // namespace cc::lower
