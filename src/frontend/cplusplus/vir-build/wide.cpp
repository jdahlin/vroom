/* wide: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

Value Emitter::runtime_call(Runtime h, Wide result,
                            Optional<const Address &> into, Scalar s,
                            const Operand &first,
                            Optional<const Operand &> second)
{
    bool x64 = r.target == vir::Target::X8664linux;
    Signature signature;
    Passing returned;
    if (r.windows)
        signature.microsoft();
    if (result != Wide::None) {
        returned = passing_of(result, x64, true, r.windows);
        signature.result(returned);
    } else {
        signature.result(s);
    }
    std::array<Value, 8> words;
    uint32_t count = 0;
    auto add = [&](const Operand &o) {
        if (o.wide == Wide::None) {
            signature.parameter(o.scalar);
            words[count++] = b->to_piece(o.v, o.scalar);
            return;
        }
        Passing p = passing_of(o.wide, x64, false, r.windows);
        signature.parameter(p);
        if (p.kind == Passing::Kind::Memory) {
            words[count++] = o.at.at;
            return;
        }
        b->load_pieces(p, o.at.at, o.at.align, &words[count]);
        count += p.pieces;
    };
    add(first);
    if (second)
        add(*second);
    Value callee = b->symbol_address(::codegen::gen::runtime_reference(h));
    if (result == Wide::None)
        return b->call(callee, signature, words.data(), count, s, true);
    std::array<Value, 4> pieces;
    b->call(callee, signature, words.data(), count, &returned, pieces.data());
    b->store_pieces(returned, into->at, into->align, pieces.data());
    return into->at;
}

Value Emitter::word_at(const Address &x, uint32_t i)
{
    return b->load({.address = b->offset(x.at, int64_t{i} * 8),
                    .scalar = Scalar::U64,
                    .align = align_at(x.align, uint64_t{i} * 8)});
}

void Emitter::store_words(const Address &x, Value low, Value high)
{
    b->store({.address = x.at, .scalar = Scalar::U64, .align = x.align}, low);
    b->store({.address = b->offset(x.at, 8),
              .scalar = Scalar::U64,
              .align = align_at(x.align, 8)},
             high);
}

/* SPEC-vir.md 7.6.2: the half at x exactly as a float or double */
Value Emitter::half_to_float(Wide w, const Address &x, Scalar to)
{
    Value v;
    if (w == Wide::Half && r.target == vir::Target::X8664linux) {
        v = runtime_call(Runtime::Extendhfsf2, Wide::None, none_value,
                         Scalar::F32, {.wide = w, .at = x});
    } else {
        Value held =
            b->load({.address = x.at, .scalar = Scalar::U16, .align = x.align});
        if (w == Wide::Half)
            return b->half_extend(held, ::codegen::gen::scalar_type(to));
        v = b->bitcast(op(Binary::Shl, held, b->integer(vir::Type::I32, 16)),
                       vir::Type::F32);
    }
    return b->convert(v, Scalar::F32, to);
}

bool Emitter::round_half(const Address &out, Wide w, Value v, Scalar from)
{
    bool twice = from == Scalar::F64;
    if (w == Wide::Half && r.target != vir::Target::X8664linux) {
        b->store({.address = out.at, .scalar = Scalar::U16, .align = out.align},
                 b->half_round(v));
        return true;
    }
    Runtime h = Runtime::Truncsfbf2;
    if (w == Wide::Half && twice)
        h = Runtime::Truncdfhf2;
    else if (w == Wide::Half)
        h = Runtime::Truncsfhf2;
    else if (twice)
        h = Runtime::Truncdfbf2;
    runtime_call(h, w, out, from, {.v = v, .scalar = from});
    return true;
}

bool Emitter::wide_from_scalar(const Address &out, Wide to, Value v,
                               Scalar from)
{
    if (from == Scalar::Ptr)
        return refuse("a conversion of a pointer to a wide type");
    bool floating = ::codegen::gen::scalar_is_float(from);
    bool is_signed = ::codegen::gen::scalar_is_signed(from);
    uint32_t size = ::codegen::gen::scalar_size(from);
    Operand operand = {.v = v, .scalar = from};
    if (is_int128(to)) {
        if (floating) {
            Runtime h = Runtime::Fixsfti;
            if (to == Wide::Signed128 && from == Scalar::F64)
                h = Runtime::Fixdfti;
            else if (to == Wide::Unsigned128 && from == Scalar::F32)
                h = Runtime::Fixunssfti;
            else if (to == Wide::Unsigned128)
                h = Runtime::Fixunsdfti;
            runtime_call(h, to, out, from, operand);
            return true;
        }
        Scalar extended = Scalar::U64;
        if (is_signed)
            extended = Scalar::I64;
        Value low = b->convert(v, from, extended);
        Value high = word(0);
        if (is_signed)
            high = b->binary(Binary::Shr, low, word(63), true, false);
        store_words(out, low, high);
        return true;
    }
    if (to == Wide::Half || to == Wide::Bfloat) {
        if (floating)
            return round_half(out, to, v, from);
        /* (through float: exact for a half, whose range ends below
           float's precision; not for every bf16) */
        if (to == Wide::Bfloat && size > 2)
            return refuse("a conversion of a wide integer to bf16");
        return round_half(out, to, b->convert(v, from, Scalar::F32),
                          Scalar::F32);
    }
    if (to == Wide::X87) {
        if (floating) {
            b->x87(vir::Type::Void, out.at, v,
                   vir::x87_operand(vir::X87Op::FromFloat));
            return true;
        }
        Value signed_value = b->convert(v, from, Scalar::I64);
        b->x87(vir::Type::Void, out.at, signed_value,
               vir::x87_operand(vir::X87Op::FromInt));
        if (!is_signed && size == 8) {
            /* (the top bit set: it was read as negative, 2**64 less) */
            Label negative = b->label(), done = b->label();
            b->branch_if(b->compare(Compare::Lt, signed_value, word(0), true),
                         negative, done);
            b->place(negative);
            Value power = x87_power_of_two(64);
            b->x87(vir::Type::Void, out.at, power,
                   vir::x87_operand(vir::X87Op::Add));
            b->branch(done);
            b->place(done);
        }
        return true;
    }
    Runtime h = Runtime::Extendsftf2;
    if (from == Scalar::F64) {
        h = Runtime::Extenddftf2;
    } else if (!floating && size <= 4) {
        Scalar promoted = Scalar::U32;
        h = Runtime::Floatunsitf;
        if (is_signed) {
            promoted = Scalar::I32;
            h = Runtime::Floatsitf;
        }
        operand = {.v = b->convert(v, from, promoted), .scalar = promoted};
    } else if (!floating) {
        h = Runtime::Floatunditf;
        if (is_signed)
            h = Runtime::Floatditf;
    }
    runtime_call(h, to, out, from, operand);
    return true;
}

Value Emitter::wide_truth(const Address &x, Wide w)
{
    if (w == Wide::X87)
        return b->x87(vir::Type::I32, x.at, x.at,
                      vir::x87_operand(vir::X87Op::Test));
    if (w == Wide::Half || w == Wide::Bfloat) {
        Value held =
            b->load({.address = x.at, .scalar = Scalar::U16, .align = x.align});
        return b->compare(
            Compare::Ne,
            op(Binary::And, held, b->integer(vir::Type::I32, 0x7fff)),
            b->integer(vir::Type::I32, 0), false);
    }
    Value high = word_at(x, 1);
    /* (binary128: every bit but the sign) */
    if (w == Wide::Quad)
        high = op(Binary::Shl, high, word(1));
    return b->compare(Compare::Ne, op(Binary::Or, word_at(x, 0), high), word(0),
                      false);
}

/* the address of a 16-byte slot holding 2**bits as an x87 value (bits 63 or
   64: two copies of 2**62 added) */
Value Emitter::x87_power_of_two(uint32_t bits)
{
    Value power = b->slot(16, 16);
    b->x87(vir::Type::Void, power, b->integer(vir::Type::I64, int64_t{1} << 62),
           vir::x87_operand(vir::X87Op::FromInt));
    for (uint32_t at = 62; at < bits; at++)
        b->x87(vir::Type::Void, power, power,
               vir::x87_operand(vir::X87Op::Add));
    return power;
}

Value Emitter::wide_to_scalar(const Address &x, Wide from, Scalar to)
{
    if (to == Scalar::Bool)
        return wide_truth(x, from);
    if (to == Scalar::Ptr)
        return refused("a conversion of a wide type to a pointer");
    bool floating = ::codegen::gen::scalar_is_float(to);
    bool is_signed = ::codegen::gen::scalar_is_signed(to);
    uint32_t size = ::codegen::gen::scalar_size(to);
    Operand operand = {.wide = from, .at = x};
    auto called = [&](Runtime h, Scalar s) {
        return runtime_call(h, Wide::None, none_value, s, operand);
    };
    if (is_int128(from)) {
        if (!floating)
            return b->convert(word_at(x, 0), Scalar::U64, to);
        Runtime h = Runtime::Floattisf;
        if (from == Wide::Signed128 && to == Scalar::F64)
            h = Runtime::Floattidf;
        else if (from == Wide::Unsigned128 && to == Scalar::F32)
            h = Runtime::Floatuntisf;
        else if (from == Wide::Unsigned128)
            h = Runtime::Floatuntidf;
        return called(h, to);
    }
    if (r.target == vir::Target::X8664linux && to == Scalar::U64 &&
        from == Wide::X87) {
        /* fistp is signed: from 2**63 up, convert x - 2**63 and add it back */
        Value scratch = b->slot(16, 16);
        Value half = x87_power_of_two(63);
        Value lower = b->x87(vir::Type::I64, x.at, scratch,
                             vir::x87_operand(vir::X87Op::ToInt, 8));
        Value shifted = b->slot(16, 16);
        b->copy(shifted, 16, x.at, x.align, 16);
        b->x87(vir::Type::Void, shifted, half,
               vir::x87_operand(vir::X87Op::Subtract));
        Value upper = b->x87(vir::Type::I64, shifted, scratch,
                             vir::x87_operand(vir::X87Op::ToInt, 8));
        upper = op(Binary::Add, upper, word(uint64_t{1} << 63));
        Value above =
            b->x87(vir::Type::I32, x.at, half,
                   vir::x87_operand(vir::X87Op::Compare,
                                    static_cast<uint32_t>(Compare::Ge)));
        return b->convert(choose(above, upper, lower), Scalar::U64, to);
    }
    if (from == Wide::Half || from == Wide::Bfloat) {
        if (floating)
            return half_to_float(from, x, to);
        return b->convert(half_to_float(from, x, Scalar::F32), Scalar::F32, to);
    }
    if (from == Wide::X87) {
        Value scratch = b->slot(16, 16);
        if (floating)
            return b->x87(::codegen::gen::scalar_type(to), x.at, scratch,
                          vir::x87_operand(vir::X87Op::ToFloat));
        /* (the widths fistp stores, as LLVM's: SPEC-vir.md 7.6.3) */
        uint32_t width = 8;
        if (is_signed && size <= 2)
            width = 2;
        else if (size <= 2 || (is_signed && size == 4))
            width = 4;
        vir::Type result = vir::Type::I32;
        Scalar held = Scalar::I32;
        if (width == 8) {
            result = vir::Type::I64;
            held = Scalar::I64;
        }
        return b->convert(b->x87(result, x.at, scratch,
                                 vir::x87_operand(vir::X87Op::ToInt, width)),
                          held, to);
    }
    if (to == Scalar::F32)
        return called(Runtime::Trunctfsf2, to);
    if (to == Scalar::F64)
        return called(Runtime::Trunctfdf2, to);
    if (size == 8) {
        if (is_signed)
            return called(Runtime::Fixtfdi, to);
        return called(Runtime::Fixunstfdi, to);
    }
    Runtime h = Runtime::Fixunstfsi;
    Scalar held = Scalar::U32;
    if (is_signed) {
        h = Runtime::Fixtfsi;
        held = Scalar::I32;
    }
    return b->convert(called(h, held), held, to);
}

bool Emitter::wide_convert(const Address &out, Wide to, const Address &x,
                           Wide from)
{
    if (to == from || (is_int128(to) && is_int128(from))) {
        uint64_t size = passing_of(to, false, false).size;
        b->copy(out.at, out.align, x.at, x.align, size);
        return true;
    }
    Operand operand = {.wide = from, .at = x};
    auto called = [&](Runtime h) {
        runtime_call(h, to, out, Scalar::I32, operand);
        return true;
    };
    auto by_sign = [&](Wide w, Runtime is_signed, Runtime is_unsigned) {
        if (w == Wide::Signed128)
            return called(is_signed);
        return called(is_unsigned);
    };
    if (from == Wide::Half || from == Wide::Bfloat) {
        /* (exact through float) */
        return wide_from_scalar(out, to, half_to_float(from, x, Scalar::F32),
                                Scalar::F32);
    }
    if (to == Wide::Half) {
        if (from == Wide::Quad)
            return called(Runtime::Trunctfhf2);
        if (from == Wide::X87)
            return called(Runtime::Truncxfhf2);
        return wide_from_scalar(out, to, wide_to_scalar(x, from, Scalar::F32),
                                Scalar::F32);
    }
    if (to == Wide::Bfloat) {
        if (from == Wide::Quad)
            return called(Runtime::Trunctfbf2);
        if (from == Wide::X87)
            return called(Runtime::Truncxfbf2);
        return refuse("a conversion of a wide integer to bf16");
    }
    if (is_int128(from)) {
        if (to == Wide::Quad)
            return by_sign(from, Runtime::Floattitf, Runtime::Floatuntitf);
        return by_sign(from, Runtime::Floattixf, Runtime::Floatuntixf);
    }
    if (is_int128(to)) {
        if (from == Wide::Quad)
            return by_sign(to, Runtime::Fixtfti, Runtime::Fixunstfti);
        return by_sign(to, Runtime::Fixxfti, Runtime::Fixunsxfti);
    }
    if (to == Wide::Quad)
        return called(Runtime::Extendxftf2);
    return called(Runtime::Trunctfxf2);
}

bool Emitter::wide_operand(SemanticIndex index, Address &x)
{
    return vector_operand(index, x);
}

bool Emitter::wide_converted(const Address &out, Wide to, SemanticIndex index)
{
    QualifiedType source = node(index).type;
    if (Wide from = wide_kind(source); from != Wide::None) {
        Address x;
        return wide_operand(index, x) && wide_convert(out, to, x, from);
    }
    Scalar from = Scalar::I64;
    if (!scalar_of(source, from))
        return refuse("a conversion from a type that is not a scalar");
    Value v = value(index);
    return v && wide_from_scalar(out, to, v, from);
}

Value Emitter::shift_count(SemanticIndex index)
{
    if (wide(node(index).type)) {
        Address x;
        if (!is_int128(wide_kind(node(index).type)) || !wide_operand(index, x))
            return refused("a shift by this wide type");
        return b->convert(word_at(x, 0), Scalar::U64, Scalar::I32);
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(node(index).type, s))
        return refused("an operand that is not a scalar");
    Value v = value(index);
    if (!v)
        return {};
    return b->convert(v, s, Scalar::I32);
}

bool Emitter::wide_apply(const Address &out, Wide w, PreprocessingOpOrPunc o,
                         const Address &x, const Address &y, Value count)
{
    Operand first = {.wide = w, .at = x}, second = {.wide = w, .at = y};
    auto called = [&](Runtime h) {
        runtime_call(h, w, out, Scalar::I32, first, second);
        return true;
    };
    if (is_int128(w)) {
        if (o == PreprocessingOpOrPunc::LessLess ||
            o == PreprocessingOpOrPunc::GreaterGreater) {
            wide_shift(out, w, o == PreprocessingOpOrPunc::LessLess, x, count);
            return true;
        }
        if (o == PreprocessingOpOrPunc::Slash) {
            if (w == Wide::Signed128)
                return called(Runtime::Divti3);
            return called(Runtime::Udivti3);
        }
        if (o == PreprocessingOpOrPunc::Percent) {
            if (w == Wide::Signed128)
                return called(Runtime::Modti3);
            return called(Runtime::Umodti3);
        }
        Value xl = word_at(x, 0), xh = word_at(x, 1);
        Value yl = word_at(y, 0), yh = word_at(y, 1);
        auto carried = [&](Value l, Value than) {
            return b->convert(b->compare(Compare::Lt, l, than, false),
                              Scalar::U32, Scalar::U64);
        };
        Value low, high;
        switch (o) {
        case PreprocessingOpOrPunc::Plus: {
            low = op(Binary::Add, xl, yl);
            auto first_operand_8232 = op(Binary::Add, xh, yh);
            auto second_operand_8232 = carried(low, xl);
            high = op(Binary::Add, first_operand_8232, second_operand_8232);
            break;
        }
        case PreprocessingOpOrPunc::Minus: {
            low = op(Binary::Sub, xl, yl);
            auto first_operand_8238 = op(Binary::Sub, xh, yh);
            auto second_operand_8238 = carried(xl, yl);
            high = op(Binary::Sub, first_operand_8238, second_operand_8238);
            break;
        }
        case PreprocessingOpOrPunc::Star: {
            low = op(Binary::Mul, xl, yl);
            Value first_operand_8219 = b->multiply_high(xl, yl, false);
            Value first_operand_8220 = op(Binary::Mul, xl, yh);
            Value second_operand_8220 = op(Binary::Mul, xh, yl);
            Value second_operand_8219 =
                op(Binary::Add, first_operand_8220, second_operand_8220);
            high = op(Binary::Add, first_operand_8219, second_operand_8219);
            break;
        }
        case PreprocessingOpOrPunc::Ampersand:
            low = op(Binary::And, xl, yl);
            high = op(Binary::And, xh, yh);
            break;
        case PreprocessingOpOrPunc::Bar:
            low = op(Binary::Or, xl, yl);
            high = op(Binary::Or, xh, yh);
            break;
        case PreprocessingOpOrPunc::Caret:
            low = op(Binary::Xor, xl, yl);
            high = op(Binary::Xor, xh, yh);
            break;
        default:
            return refuse("an operator on a wide fundamental type");
        }
        store_words(out, low, high);
        return true;
    }
    Runtime quad = Runtime::Addtf3;
    vir::X87Op x87 = vir::X87Op::Add;
    switch (o) {
    case PreprocessingOpOrPunc::Plus:
        break;
    case PreprocessingOpOrPunc::Minus:
        quad = Runtime::Subtf3;
        x87 = vir::X87Op::Subtract;
        break;
    case PreprocessingOpOrPunc::Star:
        quad = Runtime::Multf3;
        x87 = vir::X87Op::Multiply;
        break;
    case PreprocessingOpOrPunc::Slash:
        quad = Runtime::Divtf3;
        x87 = vir::X87Op::Divide;
        break;
    default:
        return refuse("an operator on a wide fundamental type");
    }
    if (w == Wide::Quad)
        return called(quad);
    if (w == Wide::X87) {
        b->copy(out.at, out.align, x.at, x.align, 16);
        b->x87(vir::Type::Void, out.at, y.at, vir::x87_operand(x87));
        return true;
    }
    auto first_operand_8297 = half_to_float(w, x, Scalar::F32);
    auto second_operand_8297 = half_to_float(w, y, Scalar::F32);
    Value result =
        arithmetic(o, first_operand_8297, second_operand_8297, Scalar::F32);
    return result && round_half(out, w, result, Scalar::F32);
}

/* [expr.shift]: an __int128 shifted by count (0 to 127), without branches */
void Emitter::wide_shift(const Address &out, Wide w, bool left,
                         const Address &x, Value count)
{
    Value low = word_at(x, 0), high = word_at(x, 1);
    Value by = b->convert(count, Scalar::I32, Scalar::U64);
    Value within = op(Binary::And, by, word(63));
    Value whole =
        b->compare(Compare::Ne, op(Binary::And, by, word(64)), word(0), false);
    Value rest = op(Binary::Sub, word(63), within);
    auto arithmetic_right = [&](Value v, Value n) {
        return b->binary(Binary::Shr, v, n, w == Wide::Signed128, false);
    };
    if (left) {
        Value carried = op(Binary::Shr, op(Binary::Shr, low, word(1)), rest);
        Value shifted = op(Binary::Shl, low, within);
        Value upper = op(Binary::Or, op(Binary::Shl, high, within), carried);
        Value low_word = choose(whole, word(0), shifted);
        Value high_word = choose(whole, shifted, upper);
        store_words(out, low_word, high_word);
        return;
    }
    Value carried = op(Binary::Shl, op(Binary::Shl, high, word(1)), rest);
    Value shifted = arithmetic_right(high, within);
    Value lower = op(Binary::Or, op(Binary::Shr, low, within), carried);
    Value filled = word(0);
    if (w == Wide::Signed128)
        filled = arithmetic_right(high, word(63));
    Value low_word = choose(whole, shifted, lower);
    Value high_word = choose(whole, filled, shifted);
    store_words(out, low_word, high_word);
}

Value Emitter::wide_compare(Compare c, Wide w, const Address &x,
                            const Address &y)
{
    if (w == Wide::X87)
        return b->x87(
            vir::Type::I32, x.at, y.at,
            vir::x87_operand(vir::X87Op::Compare, static_cast<uint32_t>(c)));
    if (w == Wide::Half || w == Wide::Bfloat) {
        Value left = half_to_float(w, x, Scalar::F32);
        Value right = half_to_float(w, y, Scalar::F32);
        return b->compare(c, left, right, true);
    }
    if (w == Wide::Quad) {
        static constexpr std::array helpers = {Runtime::Eqtf2, Runtime::Netf2,
                                               Runtime::Lttf2, Runtime::Letf2,
                                               Runtime::Gttf2, Runtime::Getf2};
        Operand second = {.wide = w, .at = y};
        Value result =
            runtime_call(helpers[static_cast<size_t>(c)], Wide::None,
                         none_value, Scalar::I32, {.wide = w, .at = x}, second);
        return b->compare(c, result, b->integer(vir::Type::I32, 0), true);
    }
    Value xl = word_at(x, 0), xh = word_at(x, 1);
    Value yl = word_at(y, 0), yh = word_at(y, 1);
    if (c == Compare::Eq || c == Compare::Ne) {
        Value low_differs = op(Binary::Xor, xl, yl);
        Value high_differs = op(Binary::Xor, xh, yh);
        return b->compare(c, op(Binary::Or, low_differs, high_differs), word(0),
                          false);
    }
    Compare strict = Compare::Gt;
    if (c == Compare::Lt || c == Compare::Le)
        strict = Compare::Lt;
    Value above = b->compare(strict, xh, yh, w == Wide::Signed128);
    Value level = b->compare(Compare::Eq, xh, yh, false);
    Value below = b->compare(c, xl, yl, false);
    return op(Binary::Or, above, op(Binary::And, level, below));
}

/* [lex.fcon], [lex.icon]: as the C lowering's constants */
bool Emitter::wide_constant(const Address &out, Wide w, const SemanticNode &n)
{
    bool known = n.evaluation == Constness::Constant;
    if (is_int128(w)) {
        if (!known)
            return refuse("a constant whose value analysis does not know");
        Value high = word(0);
        if (w == Wide::Signed128 && static_cast<int64_t>(n.value) < 0)
            high = word(~uint64_t{0});
        store_words(out, word(n.value), high);
        return true;
    }
    if (w == Wide::Half || w == Wide::Bfloat) {
        if (!known)
            return refuse("a constant whose value analysis does not know");
        uint32_t half = 0;
        if (w == Wide::Half)
            half = half_storage_bits(n.value);
        else
            half = float_storage_bits(n.value) >> 16;
        b->store({.address = out.at, .scalar = Scalar::U16, .align = out.align},
                 b->integer(vir::Type::I32, half));
        return true;
    }
    int precision = 112;
    if (w == Wide::X87)
        precision = VSOFTFLOAT_X87_80;
    common::F128U q = 0;
    if (known) {
        double d = floating_value(n.value);
        if (d != d)
            return refuse("a NaN constant");
        q = common::softfloat_of_double(d);
    } else if (a.floating_literal_at(n.at)) {
        /* the lexer's exact value of a literal a double does not hold */
        const LiteralValue &literal = a.literal_value(n.at);
        q = (static_cast<common::F128U>(literal.wide_bits_high) << 64) |
            literal.wide_bits_low;
    } else {
        OwnedBuffer spelled;
        a.token_spelling(n.at, spelled.get());
        size_t length = spelled.size();
        while (length && (spelled.data()[length - 1] == 'l' ||
                          spelled.data()[length - 1] == 'L'))
            length--;
        if (!length || length == spelled.size())
            return refuse("a constant whose value analysis does not know");
        q = common::softfloat_parse_with_precision(spelled.data(), length,
                                                   precision);
    }
    store_quad(out, w, q);
    return true;
}

/* a long double (binary128 or x87) of the bits q */
void Emitter::store_quad(const Address &out, Wide w, common::F128U q)
{
    auto low = static_cast<uint64_t>(q);
    auto high = static_cast<uint64_t>(q >> 64);
    if (w == Wide::X87) {
        std::array<uint8_t, 10> bytes = {};
        common::softfloat_to_x87(q, bytes.data());
        high = 0;
        memcpy(&low, bytes.data(), 8);
        memcpy(&high, bytes.data() + 8, 2);
    }
    store_words(out, word(low), word(high));
}

/* [ext:gnu_library_builtins] the NaN a string literal argument of
   __builtin_nan or nans names, of fraction bits; false: not a literal that
   names one */
bool Emitter::nan_literal(SemanticIndex argument, int fraction, bool signaling,
                          common::F128U &q) const
{
    while (node(argument).kind == SemanticNode::Kind::Conversion)
        argument =
            node(argument).as<SemanticNode::Kind::Conversion>().operand();
    std::array<char, 64> text = {};
    return node(argument).kind == SemanticNode::Kind::StringLiteral &&
           asm_string(node(argument).at, text.data(), text.size()) &&
           strlen(text.data()) + 1 == a.size_of_type(node(argument).type) &&
           common::softfloat_nan_payload(text.data(), fraction, signaling, &q);
}

/* what of a wide object's initialization is not the objects' common one */
bool Emitter::wide_initialize(const Address &x, QualifiedType t,
                              SemanticIndex init, bool &handled)
{
    const SemanticNode &n = node(init);
    Wide w = wide_kind(t);
    handled = true;
    switch (n.kind) {
    case SemanticNode::Kind::Constant:
        return wide_constant(x, w, n);
    case SemanticNode::Kind::InitializerList: {
        auto initializer_list_node =
            n.as<SemanticNode::Kind::InitializerList>();
        if (!initializer_list_node.elements_count()) {
            b->fill(x.at, x.align, 0, copy_size(t));
            return true;
        }
        if (initializer_list_node.elements_count() != 1)
            return refuse("a list for what is not a class or array");
        return initialize(
            x, t, a.semantics.nodes(initializer_list_node.elements_first())[0]);
    }
    case SemanticNode::Kind::ComplexPart: {
        /* __real__ and __imag__ of a _Complex long double: the part's bytes */
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        if (n.op > 1 || !complex(node(complex_part_node.operand()).type))
            return refuse("a part of this complex");
        Address from;
        if (!object_bytes(complex_part_node.operand(), from))
            return false;
        uint64_t at = n.op * a.size_of_type(n.type);
        copy_object(x,
                    {.at = b->offset(from.at, static_cast<int64_t>(at)),
                     .align = align_at(from.align, at)},
                    t);
        return true;
    }
    case SemanticNode::Kind::Increment: {
        Address object;
        return wide_increment(n, object, x);
    }
    case SemanticNode::Kind::Unary: {
        auto unary_node = n.as<SemanticNode::Kind::Unary>();
        auto o = preprocessing_op_or_punc_primary(n.operator_token());
        if (o == PreprocessingOpOrPunc::Plus)
            return initialize(x, t, unary_node.operand());
        Address from;
        if (!wide_operand(unary_node.operand(), from))
            return false;
        if (o == PreprocessingOpOrPunc::Tilde && is_int128(w)) {
            Value ones = word(~uint64_t{0});
            Value low_flipped = op(Binary::Xor, word_at(from, 0), ones);
            Value high_flipped = op(Binary::Xor, word_at(from, 1), ones);
            store_words(x, low_flipped, high_flipped);
            return true;
        }
        if (o != PreprocessingOpOrPunc::Minus)
            return refuse("a unary operator");
        if (is_int128(w)) {
            Address zero = temporary_object(t);
            store_words(zero, word(0), word(0));
            return wide_apply(x, w, PreprocessingOpOrPunc::Minus, zero, from,
                              {});
        }
        if (w == Wide::X87) {
            b->x87(vir::Type::Void, x.at, from.at,
                   vir::x87_operand(vir::X87Op::Negate));
            return true;
        }
        if (w == Wide::Quad) {
            Value first_operand_8481 = word_at(from, 0);
            Value second_operand_8481 =
                op(Binary::Xor, word_at(from, 1), word(uint64_t{1} << 63));
            store_words(x, first_operand_8481, second_operand_8481);
            return true;
        }
        Value held = b->load(
            {.address = from.at, .scalar = Scalar::U16, .align = from.align});
        b->store({.address = x.at, .scalar = Scalar::U16, .align = x.align},
                 op(Binary::Xor, held, b->integer(vir::Type::I32, 0x8000)));
        return true;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = n.as<SemanticNode::Kind::Binary>();
        auto o = preprocessing_op_or_punc_primary(n.operator_token());
        Address left, right;
        Value count;
        if (wide_kind(node(binary_node.left()).type) != w)
            return refuse("an operator on a wide fundamental type");
        if (!wide_operand(binary_node.left(), left))
            return false;
        if (o == PreprocessingOpOrPunc::LessLess ||
            o == PreprocessingOpOrPunc::GreaterGreater) {
            count = shift_count(binary_node.right());
            if (!count)
                return false;
        } else if (wide_kind(node(binary_node.right()).type) != w) {
            return refuse("an operator on a wide fundamental type");
        } else if (!wide_operand(binary_node.right(), right)) {
            return false;
        }
        return wide_apply(x, w, o, left, right, count);
    }
    case SemanticNode::Kind::Conversion: {
        auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
        auto kind = n.conversion();
        if (kind == ConversionKind::Integral ||
            kind == ConversionKind::Floating ||
            kind == ConversionKind::FloatingIntegral)
            return wide_converted(x, w, conversion_node.operand());
        if (kind != ConversionKind::LvalueToRvalue ||
            node(conversion_node.operand()).type.cv().has(cv_volatile) ||
            node(conversion_node.operand()).kind != SemanticNode::Kind::Entity)
            break;
        /* [basic.def.odr]/4: a constant's value, as the C lowering's read */
        const Entity &v =
            a.entity_table[node(conversion_node.operand()).entity_a()];
        if (v.kind != Entity::Kind::Variable)
            break;
        if (v.usable == Constness::Constant) {
            SemanticNode held = n;
            held.value = v.value;
            held.evaluation = Constness::Constant;
            return wide_constant(x, w, held);
        }
        /* (a constant's: a mutable constinit variable is read as it is) */
        if (v.long_double_value &&
            (v.constexpr_ || v.type.cv().has(cv_const)) &&
            !v.gnu_flags.has(GnuFlag::Weak)) {
            /* the binary128 bits the evaluator found, as x87's or
               binary128's own words */
            store_quad(x, w,
                       a.wide_variable_value(a.variable_of(
                           node(conversion_node.operand()).entity_a())));
            return true;
        }
        if (v.wide_value) {
            common::UInt128 held = a.wide_variable_value(
                a.variable_of(node(conversion_node.operand()).entity_a()));
            store_words(x, word(static_cast<uint64_t>(held)),
                        word(static_cast<uint64_t>(held >> 64)));
            return true;
        }
        if (!v.automatic && v.linkage_of_name != Entity::Linkage::External &&
            v.type.cv().has(cv_const) && v.definition) {
            /* (a half's value is the analysis's exactly) */
            const SemanticNode &d = node(v.definition);
            if ((w == Wide::Half || w == Wide::Bfloat) &&
                d.category == ValueCategory::Prvalue &&
                d.evaluation == Constness::Constant && wide_kind(d.type) == w)
                return wide_constant(x, w, d);
        }
        break;
    }
    default:
        break;
    }
    handled = false;
    return true;
}

/* [expr.pre.incr], [expr.post.incr]: the object, and its old value to old */
bool Emitter::wide_increment(const SemanticNode &n, Address &object,
                             Optional<const Address &> old)
{
    auto increment_node = n.as<SemanticNode::Kind::Increment>();
    QualifiedType t = node(increment_node.operand()).type;
    Wide w = wide_kind(t);
    if (w == Wide::None || !address_of(increment_node.operand(), object))
        return refuse("an increment of this wide object");
    auto k = n.increment();
    Address before = temporary_object(t);
    b->copy(before.at, before.align, object.at, object.align, copy_size(t));
    Address one = temporary_object(t);
    if (is_int128(w))
        store_words(one, word(1), word(0));
    else if (!wide_from_scalar(one, w, b->floating(vir::Type::F32, 1),
                               Scalar::F32))
        return false;
    PreprocessingOpOrPunc o = PreprocessingOpOrPunc::Plus;
    if (k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement)
        o = PreprocessingOpOrPunc::Minus;
    if (!wide_apply(object, w, o, before, one, {}))
        return false;
    if (!old)
        return true;
    const Address *result = &object;
    if (k == IncrementKind::PostIncrement || k == IncrementKind::PostDecrement)
        result = &before;
    b->copy(old->at, old->align, result->at, result->align, copy_size(t));
    return true;
}

/* [expr.ass]/6: E1 op= E2 where one of the types is wide */
bool Emitter::wide_compound(const SemanticNode &n, Place &p)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    QualifiedType target = node(assignment_node.left()).type;
    PreprocessingOpOrPunc o = PreprocessingOpOrPunc::Plus;
    if (!compound_operator(preprocessing_op_or_punc_primary(n.operator_token()),
                           o))
        return refuse("a compound assignment");
    bool shift = o == PreprocessingOpOrPunc::LessLess ||
                 o == PreprocessingOpOrPunc::GreaterGreater;
    Wide to = wide_kind(target), in = wide_kind(assignment_node.computation());
    Scalar computation = Scalar::I64, scalar = Scalar::I64;
    if (in == Wide::None &&
        !scalar_of(assignment_node.computation(), computation))
        return refuse("a compound assignment's computation type");
    if (to == Wide::None && !scalar_of(target, scalar))
        return refuse("a compound assignment's operand of another type");
    /* [expr.ass]/1: the right operand first */
    Address right;
    Value v, count;
    if (shift) {
        count = shift_count(assignment_node.right());
        if (!count)
            return false;
    } else if (in != Wide::None) {
        if (wide_kind(node(assignment_node.right()).type) != in ||
            !wide_operand(assignment_node.right(), right))
            return refuse("a compound assignment's operand of another type");
    } else {
        Scalar s = Scalar::I64;
        if (!scalar_of(node(assignment_node.right()).type, s) ||
            s != computation)
            return refuse("a compound assignment's operand of another type");
        v = value(assignment_node.right());
        if (!v)
            return false;
    }
    Address x;
    if (to != Wide::None) {
        if (!address_of(assignment_node.left(), x))
            return false;
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
    } else {
        if (!place(assignment_node.left(), p))
            return false;
    }
    if (in == Wide::None) {
        Value held;
        if (to != Wide::None)
            held = wide_to_scalar(x, to, computation);
        else
            held = b->convert(b->load(p), scalar, computation);
        if (!held)
            return false;
        if (shift)
            v = b->convert(count, Scalar::I32, computation);
        Value result = arithmetic(o, held, v, computation);
        if (!result)
            return false;
        if (to != Wide::None)
            return wide_from_scalar(x, to, result, computation);
        if (scalar == Scalar::Bool)
            b->store(p, truth(result, computation));
        else
            b->store(p, b->convert(result, computation, scalar));
        return true;
    }
    Address held = temporary_object(assignment_node.computation());
    if (to != Wide::None) {
        if (!wide_convert(held, in, x, to))
            return false;
    } else if (!wide_from_scalar(held, in, b->load(p), scalar)) {
        return false;
    }
    Address result = temporary_object(assignment_node.computation());
    if (!wide_apply(result, in, o, held, right, count))
        return false;
    if (to != Wide::None)
        return wide_convert(x, to, result, in);
    Value narrowed = wide_to_scalar(result, in, scalar);
    if (!narrowed)
        return false;
    b->store(p, narrowed);
    return true;
}

/* [expr.spaceship]/4-7: the comparison category's value of <=> on
   arithmetic, enumeration or pointer operands */
bool Emitter::three_way(const Address &x, QualifiedType t,
                        const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    EntityIndex category = record(t).entity;
    Optional<const SemanticAnalysis::OrderingCategory &> known =
        a.ordering_category_values(a.class_of(category));
    if (!known || !known->known)
        return refuse("a three-way comparison of this category");
    const Entity &c = a.entity_table[category];
    EntityIndex member = a.class_members[c.first_member];
    Scalar field = Scalar::I8;
    if (!scalar_of(a.entity_table[member].type, field))
        return refuse("a three-way comparison of this category");
    QualifiedType type = node(binary_node.left()).type;
    Wide w = wide_kind(type);
    Scalar s = Scalar::I64;
    Value left, right;
    Address first, second;
    if (w != Wide::None) {
        if (wide_kind(node(binary_node.right()).type) != w ||
            !wide_operand(binary_node.left(), first) ||
            !wide_operand(binary_node.right(), second))
            return refuse("a three-way comparison");
    } else {
        Scalar other = Scalar::I64;
        if (!scalar_of(type, s) ||
            !scalar_of(node(binary_node.right()).type, other) || s != other)
            return refuse("a three-way comparison");
        left = value(binary_node.left());
        if (!left)
            return false;
        right = value(binary_node.right());
        if (!right)
            return false;
    }
    auto compare = [&](Compare how) {
        if (w != Wide::None)
            return wide_compare(how, w, first, second);
        return b->compare(how, left, right,
                          ::codegen::gen::scalar_is_signed(s));
    };
    auto of = [&](int i) {
        return b->integer(vir::Type::I32, known->values[i]);
    };
    /* less, equal, greater, unordered */
    Value chosen = choose(compare(Compare::Gt), of(2), of(3));
    auto first_operand_8760 = compare(Compare::Eq);
    auto second_operand_8760 = of(1);
    chosen = choose(first_operand_8760, second_operand_8760, chosen);
    auto first_operand_8763 = compare(Compare::Lt);
    auto second_operand_8763 = of(0);
    chosen = choose(first_operand_8763, second_operand_8763, chosen);
    b->fill(x.at, x.align, 0, copy_size(t));
    auto offset = static_cast<int64_t>(a.entity_table[member].details().offset);
    Value stored_at = b->offset(x.at, offset);
    Value stored = b->convert(chosen, Scalar::I32, field);
    b->store({.address = stored_at,
              .scalar = field,
              .align = align_at(x.align, static_cast<uint64_t>(offset))},
             stored);
    return true;
}

} // namespace cplusplus::codegen::virbuild
