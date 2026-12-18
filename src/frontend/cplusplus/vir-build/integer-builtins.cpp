/* integer-builtins: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* ... of operands of different signedness, one of them 64 bits: each as a
   sign and a magnitude, so that no 64-bit type need hold the exact result */
Value Emitter::mixed_overflow(::codegen::gen::Binary o, Signed x, Signed y,
                              ::codegen::gen::Scalar to, Value &stored)
{
    using ::codegen::gen::Binary;
    using ::codegen::gen::Compare;
    using ::codegen::gen::Scalar;
    Value zero = word(0);
    auto wide = [&](Value flag) {
        return b->convert(flag, Scalar::U32, Scalar::I64);
    };
    auto below = [&](Value l, Value m) {
        return wide(b->compare(Compare::Lt, l, m, false));
    };
    auto differs = [&](Value l, Value m) {
        return wide(b->compare(Compare::Ne, l, m, false));
    };
    /* v, negated if negative (0 or 1) */
    auto negated = [&](Value v, Value negative) {
        Value m = op(Binary::Sub, zero, negative);
        return op(Binary::Sub, op(Binary::Xor, v, m), m);
    };
    auto sign = [&](const Signed &v) {
        if (!v.is_signed)
            return zero;
        return wide(b->compare(Compare::Lt, v.value, zero, true));
    };
    Value xs = sign(x), ys = sign(y);
    Value xm = negated(x.value, xs), ym = negated(y.value, ys);
    if (o == Binary::Sub)
        ys = op(Binary::Xor, ys, word(1));
    Value magnitude, negative, over;
    if (o == Binary::Mul) {
        magnitude = op(Binary::Mul, xm, ym);
        negative = op(Binary::Xor, xs, ys);
        over = differs(b->multiply_high(xm, ym, false), zero);
    } else {
        Value apart = op(Binary::Xor, xs, ys);
        Value sum = op(Binary::Add, xm, ym);
        Value less = below(xm, ym);
        Value difference = negated(op(Binary::Sub, xm, ym), less);
        Value m = op(Binary::Sub, zero, apart);
        magnitude = op(Binary::Xor, sum,
                       op(Binary::And, op(Binary::Xor, sum, difference), m));
        /* of opposite signs: that of the larger */
        negative = op(Binary::Xor, xs, op(Binary::And, apart, less));
        Value wrapped = below(sum, xm);
        Value same_signs = op(Binary::Xor, apart, word(1));
        over = op(Binary::And, wrapped, same_signs);
    }
    stored = negated(magnitude, negative);
    uint32_t bits = ::codegen::gen::scalar_size(to) * 8;
    uint64_t largest = ~uint64_t{0} >> (64 - bits);
    Value out_of_range;
    if (::codegen::gen::scalar_is_signed(to)) {
        largest >>= 1;
        out_of_range =
            below(op(Binary::Add, word(largest), negative), magnitude);
    } else {
        Value too_big = below(word(largest), magnitude);
        Value nonzero = differs(magnitude, zero);
        Value negative_nonzero = op(Binary::And, negative, nonzero);
        out_of_range = op(Binary::Or, too_big, negative_nonzero);
    }
    over = op(Binary::Or, over, out_of_range);
    return b->convert(over, Scalar::I64, Scalar::U32);
}

/* [ext:gnu_library_builtins] __builtin_{,s,u}{add,sub,mul}{,l,ll}_overflow
   and __builtin_addc: the exact result stored truncated, true if it does
   not fit */
Value Emitter::overflow_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    bool borrow = call_node.arguments_count() == 4 &&
                  (name == "subcb" || name == "subcs" || name == "subc" ||
                   name == "subcl" || name == "subcll");
    bool carry =
        borrow || (call_node.arguments_count() == 4 &&
                   (name == "addcb" || name == "addcs" || name == "addc" ||
                    name == "addcl" || name == "addcll"));
    Binary o = Binary::Add;
    if (!carry) {
        if (call_node.arguments_count() != 3 || !name.contains("_overflow"))
            return {};
        if (name.contains("add"))
            o = Binary::Add;
        else if (name.contains("sub"))
            o = Binary::Sub;
        else if (name.contains("mul"))
            o = Binary::Mul;
        else
            return {};
    }
    QualifiedType pointer = node(items[call_node.arguments_count() - 1]).type;
    if (record(pointer).kind != Type::Kind::Pointer)
        return {};
    Wide w = wide_kind(record(pointer).operand);
    if (!carry && is_int128(w) && wide_kind(node(items[0]).type) == w &&
        wide_kind(node(items[1]).type) == w) {
        handled = true;
        return int128_overflow(items, o, w == Wide::Signed128);
    }
    Scalar left = Scalar::I64, right = Scalar::I64, to = Scalar::I64;
    if (!scalar_of(node(items[0]).type, left) ||
        !scalar_of(node(items[1]).type, right) ||
        !scalar_of(record(pointer).operand, to))
        return {};
    /* a typed form's operands are converted to its type, the result's
       (the analysis leaves them as written) */
    Scalar written_left = left, written_right = right;
    if (!carry && !(name == "add_overflow") && !(name == "sub_overflow") &&
        !(name == "mul_overflow"))
        left = right = to;
    bool left_signed = ::codegen::gen::scalar_is_signed(left);
    bool right_signed = ::codegen::gen::scalar_is_signed(right);
    bool to_signed = ::codegen::gen::scalar_is_signed(to);
    bool same = left_signed == right_signed && left_signed == to_signed;
    bool narrow = ::codegen::gen::scalar_size(left) <= 4 &&
                  ::codegen::gen::scalar_size(right) <= 4;
    handled = true;
    Value x = value(items[0]);
    if (!x)
        return {};
    Value y = value(items[1]);
    if (!y)
        return {};
    Value carried;
    if (carry) {
        carried = value(items[2]);
        if (!carried)
            return {};
    }
    Value out = value(items[call_node.arguments_count() - 1]);
    if (!out)
        return {};
    uint32_t size = ::codegen::gen::scalar_size(to);
    Place result = {.address = out, .scalar = to, .align = size};
    if (carry) {
        /* (unsigned, all of one width) */
        Scalar computed = left;
        if (::codegen::gen::scalar_size(left) < 4)
            computed = Scalar::I32;
        Binary step = Binary::Add;
        if (borrow)
            step = Binary::Sub;
        Value first = b->convert(op(step, x, y), computed, to);
        Value sum = b->convert(op(step, first, carried), computed, to);
        Value over;
        if (borrow) {
            Value below = b->compare(Compare::Lt, x, y, false);
            Value below_carried =
                b->compare(Compare::Lt, first, carried, false);
            over = op(Binary::Or, below, below_carried);
        } else {
            Value wrapped = b->compare(Compare::Lt, first, x, false);
            Value wrapped_again = b->compare(Compare::Lt, sum, first, false);
            over = op(Binary::Or, wrapped, wrapped_again);
        }
        b->store(result, b->convert(over, Scalar::I32, to));
        return sum;
    }
    x = b->convert(b->convert(x, written_left, left), left, Scalar::I64);
    y = b->convert(b->convert(y, written_right, right), right, Scalar::I64);
    Value zero = word(0);
    if (!same && !narrow) {
        Value stored;
        Value over =
            mixed_overflow(o, {.value = x, .is_signed = left_signed},
                           {.value = y, .is_signed = right_signed}, to, stored);
        b->store(result, b->convert(stored, Scalar::I64, to));
        return over;
    }
    Value exact = op(o, x, y);
    /* whether exact is read as a signed number: a sum or difference of
       narrow operands of unsigned types is when the result is */
    bool exact_signed = left_signed || right_signed;
    if (o != Binary::Mul && narrow)
        exact_signed = true;
    if (!narrow)
        exact_signed = to_signed;
    Value over;
    if (!narrow) {
        /* the 64-bit operation's own overflow */
        if (o == Binary::Mul) {
            Value high = b->multiply_high(x, y, to_signed);
            Value expected = zero;
            if (to_signed)
                expected = b->binary(Binary::Shr, exact, word(63), true, false);
            over = b->compare(Compare::Ne, high, expected, false);
        } else if (!to_signed && o == Binary::Add) {
            over = b->compare(Compare::Lt, exact, x, false);
        } else if (!to_signed) {
            over = b->compare(Compare::Lt, x, y, false);
        } else {
            Value other = op(Binary::Xor, y, exact);
            if (o == Binary::Sub)
                other = op(Binary::Xor, x, y);
            over = b->compare(Compare::Lt,
                              op(Binary::And, op(Binary::Xor, x, exact), other),
                              zero, true);
        }
    } else {
        over = b->integer(vir::Type::I32, 0);
    }
    /* then whether the result type holds it */
    if (size < 8) {
        Value back =
            b->convert(b->convert(exact, Scalar::I64, to), to, Scalar::I64);
        over =
            op(Binary::Or, over, b->compare(Compare::Ne, back, exact, false));
    }
    if (exact_signed != to_signed)
        over = op(Binary::Or, over, b->compare(Compare::Lt, exact, zero, true));
    b->store(result, b->convert(exact, Scalar::I64, to));
    return over;
}

/* __builtin_add_overflow, _sub_ and _mul_ with all three operands __int128
   of one signedness: the wrapped result stored, whether it overflowed */
Value Emitter::int128_overflow(NodeList items, Binary o, bool is_signed)
{
    Address x, y;
    if (!wide_operand(items[0], x) || !wide_operand(items[1], y))
        return {};
    Value out = value(items[2]);
    if (!out)
        return {};
    Value xl = word_at(x, 0), xh = word_at(x, 1);
    Value yl = word_at(y, 0), yh = word_at(y, 1);
    Value zero = word(0);
    auto below = [&](Value l, Value than) {
        return b->convert(b->compare(Compare::Lt, l, than, false), Scalar::U32,
                          Scalar::U64);
    };
    auto negative = [&](Value v) {
        return b->compare(Compare::Lt, v, zero, true);
    };
    Value low, high, over;
    if (o == Binary::Add) {
        low = op(Binary::Add, xl, yl);
        Value carry = below(low, xl);
        Value halves = op(Binary::Add, xh, yh);
        high = op(Binary::Add, halves, carry);
        if (is_signed) {
            Value x_flips = op(Binary::Xor, xh, high);
            Value y_flips = op(Binary::Xor, yh, high);
            over = negative(op(Binary::And, x_flips, y_flips));
        } else {
            Value wrapped = b->compare(Compare::Lt, halves, xh, false);
            Value wrapped_again = b->compare(Compare::Lt, high, halves, false);
            over = op(Binary::Or, wrapped, wrapped_again);
        }
    } else if (o == Binary::Sub) {
        low = op(Binary::Sub, xl, yl);
        Value borrow = below(xl, yl);
        Value halves = op(Binary::Sub, xh, yh);
        high = op(Binary::Sub, halves, borrow);
        if (is_signed) {
            Value signs_differ = op(Binary::Xor, xh, yh);
            Value result_flips = op(Binary::Xor, xh, high);
            over = negative(op(Binary::And, signs_differ, result_flips));
        } else {
            Value under = b->compare(Compare::Lt, xh, yh, false);
            Value under_borrow = b->compare(Compare::Lt, halves, borrow, false);
            over = op(Binary::Or, under, under_borrow);
        }
    } else {
        /* the magnitudes' unsigned product, then the sign */
        Value minus = zero;
        auto negated = [&](Value &l, Value &h, Value mask) {
            Value flipped = op(Binary::Xor, l, mask);
            Value borrow = below(flipped, mask);
            l = op(Binary::Sub, flipped, mask);
            h = op(Binary::Sub, op(Binary::Sub, op(Binary::Xor, h, mask), mask),
                   borrow);
        };
        if (is_signed) {
            Value x_sign = b->binary(Binary::Shr, xh, word(63), true, false);
            Value y_sign = b->binary(Binary::Shr, yh, word(63), true, false);
            negated(xl, xh, x_sign);
            negated(yl, yh, y_sign);
            minus = op(Binary::Xor, x_sign, y_sign);
        }
        low = op(Binary::Mul, xl, yl);
        Value carried = b->multiply_high(xl, yl, false);
        Value first = op(Binary::Add, carried, op(Binary::Mul, xl, yh));
        high = op(Binary::Add, first, op(Binary::Mul, xh, yl));
        auto set = [&](Value v) {
            return b->compare(Compare::Ne, v, zero, false);
        };
        Value x_set = set(xh);
        Value y_set = set(yh);
        over = op(Binary::And, x_set, y_set);
        over = op(Binary::Or, over, set(b->multiply_high(xl, yh, false)));
        over = op(Binary::Or, over, set(b->multiply_high(xh, yl, false)));
        over = op(Binary::Or, over,
                  b->compare(Compare::Lt, first, carried, false));
        over =
            op(Binary::Or, over, b->compare(Compare::Lt, high, first, false));
        if (is_signed) {
            /* the magnitude fits: below 2^127, or 2^127 itself negated */
            Value top = word(uint64_t{1} << 63);
            Value past = b->compare(Compare::Lt, top, high, false);
            Value first_operand_12029 =
                b->compare(Compare::Eq, high, top, false);
            auto first_operand_12086 = set(low);
            auto second_operand_12086 =
                b->compare(Compare::Eq, minus, zero, false);
            Value second_operand_12029 =
                op(Binary::Or, first_operand_12086, second_operand_12086);
            Value at =
                op(Binary::And, first_operand_12029, second_operand_12029);
            over = op(Binary::Or, over, op(Binary::Or, past, at));
            negated(low, high, minus);
        }
    }
    b->store({.address = out, .scalar = Scalar::U64, .align = 16}, low);
    b->store(
        {.address = b->offset(out, word(8)), .scalar = Scalar::U64, .align = 8},
        high);
    return over;
}

/* [ext:clang_builtin_functions], [ext:gnu_library_builtins]: the bit
   operations of one integer */
/* the one bits of an i32 or i64; without the instruction, the sums of
   neighbouring bit fields */
Value Emitter::population(Value x)
{
    if (r.popcount)
        return b->bits(vir::Op::Popcnt, x);
    using ::codegen::gen::Binary;
    vir::Type t = x.type;
    auto of = [&](Binary what, Value l, Value m) {
        return b->binary(what, l, m, false, false);
    };
    auto repeated = [&](uint64_t v) {
        if (t == vir::Type::I32)
            v = static_cast<uint32_t>(v);
        return b->integer(t, static_cast<int64_t>(v));
    };
    auto shifted = [&](Value y, uint64_t by) {
        return of(Binary::Shr, y, repeated(by));
    };
    Value halves = shifted(x, 1);
    Value odd_bits = of(Binary::And, halves, repeated(0x5555555555555555));
    x = of(Binary::Sub, x, odd_bits);
    Value pairs = repeated(0x3333333333333333);
    Value low_pairs = of(Binary::And, x, pairs);
    Value quarters = shifted(x, 2);
    Value high_pairs = of(Binary::And, quarters, pairs);
    x = of(Binary::Add, low_pairs, high_pairs);
    Value nibbles = shifted(x, 4);
    Value summed = of(Binary::Add, x, nibbles);
    x = of(Binary::And, summed, repeated(0x0f0f0f0f0f0f0f0f));
    uint64_t top = 56;
    if (t == vir::Type::I32)
        top = 24;
    Value bytes = of(Binary::Mul, x, repeated(0x0101010101010101));
    return shifted(bytes, top);
}

/* the leading (Clz) or trailing (Ctz) zeros of an i64, 64 of zero.  x86-64's
   bsr and bsf leave zero undefined: count with one bit set at the far end,
   then add the zero case */
Value Emitter::count_zeros(vir::Op bit, Value y)
{
    if (r.target != vir::Target::X8664linux)
        return b->bits(bit, y);
    uint64_t end = 1;
    if (bit == vir::Op::Ctz)
        end = uint64_t{1} << 63;
    Value counted = b->bits(bit, op(::codegen::gen::Binary::Or, y, word(end)),
                            vir::VirInsnFlagNz);
    Value none =
        b->convert(b->compare(::codegen::gen::Compare::Eq, y, word(0), false),
                   ::codegen::gen::Scalar::U32, ::codegen::gen::Scalar::I64);
    return op(::codegen::gen::Binary::Add, counted, none);
}

/* [ext:clang_builtin_functions] __builtin_cpu_init, _supports and _is: as
   clang, reads of the tables libgcc or compiler-rt fills */
Value Emitter::cpu_builtin(const SemanticNode &n, Name name)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    using ::codegen::gen::Binary;
    using ::codegen::gen::Scalar;
    if (name == "cpu_init") {
        Signature none;
        b->call(b->symbol_address(
                    r.unit.cpu_symbol("__cpu_indicator_init", 0).index),
                none, Scalar::Ptr, false);
        return {};
    }
    bool is = name == "cpu_is";
    if ((!is && !(name == "cpu_supports")) || call_node.arguments_count() != 1)
        return refused("a CPU builtin");
    SemanticIndex literal = a.semantics.nodes(call_node.arguments_first())[0];
    while (node(literal).kind == SemanticNode::Kind::Conversion)
        literal = node(literal).as<SemanticNode::Kind::Conversion>().operand();
    std::array<char, 64> text = {};
    cc::AstCpuQuery q;
    if (node(literal).kind != SemanticNode::Kind::StringLiteral ||
        !asm_string(node(literal).at, text.data(), text.size()) ||
        !cc::ast_builder_x86_cpu_query(text.data(), is, &q))
        return refused("a CPU builtin's name");
    if (!q.table[0])
        return b->integer(vir::Type::I32, 0);
    uint32_t words = 3;
    if (!strcmp(q.table, "__cpu_model"))
        words = 4;
    Value at =
        b->offset(b->symbol_address(r.unit.cpu_symbol(q.table, words).index),
                  int64_t{4} * q.word);
    Value word = b->load({.address = at, .scalar = Scalar::U32, .align = 4});
    if (is)
        return b->compare(::codegen::gen::Compare::Eq, word,
                          b->integer(vir::Type::I32, q.value), false);
    word = b->binary(Binary::Shr, word, b->integer(vir::Type::I32, q.value),
                     false, false);
    return b->binary(Binary::And, word, b->integer(vir::Type::I32, 1), false,
                     false);
}

Value Emitter::bit_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    bool stdc = name.starts_with("stdc_");
    bool counted = name == "clzg" || name == "ctzg";
    bool swap = name == "bswapg" || name == "bswap16";
    bool reverse = name.starts_with("bitreverse");
    bool redundant = name == "clrsb" || name == "clrsbl" || name == "clrsbll";
    bool popcountg = name == "popcountg" && call_node.arguments_count() == 1;
    if (!(stdc || counted || swap || reverse || redundant || popcountg))
        return {};
    Name what = name;
    if (stdc)
        what = name.from(5);
    if (!call_node.arguments_count() || call_node.arguments_count() > 2 ||
        (call_node.arguments_count() == 2 && !counted))
        return {};
    Scalar from = Scalar::U32, to = Scalar::U32;
    /* [ext:clang_bit_int] std::bitset's popcountg of an integer converted
       to unsigned _BitInt(N): the operand's low N bits */
    if (popcountg && record(node(items[0]).type).kind == Type::Kind::BitInt) {
        const SemanticNode &converted = node(items[0]);
        uint64_t bits = record(converted.type).bound;
        /* (through conversions to that one type alone: another width or
           signedness would truncate or extend on the way, and a _BitInt
           object is no conversion) */
        SemanticIndex operand = items[0];
        while (record(node(operand).type).kind == Type::Kind::BitInt) {
            if (node(operand).kind != SemanticNode::Kind::Conversion ||
                !node(operand).as<SemanticNode::Kind::Conversion>().operand() ||
                node(operand).type.unqualified() !=
                    converted.type.unqualified())
                return {};
            operand =
                node(operand).as<SemanticNode::Kind::Conversion>().operand();
        }
        if (bits > 64 || !scalar_of(node(operand).type, from) ||
            !scalar_of(n.type, to) || ::codegen::gen::scalar_is_float(from) ||
            ::codegen::gen::scalar_size(from) * 8 < bits)
            return {};
        handled = true;
        Value v = value(operand);
        if (!v)
            return {};
        Value low = op(Binary::And, b->convert(v, from, Scalar::I64),
                       word(~uint64_t{0} >> (64 - bits)));
        return b->convert(population(low), Scalar::I64, to);
    }
    if (!scalar_of(node(items[0]).type, from) || !scalar_of(n.type, to) ||
        ::codegen::gen::scalar_is_float(from) || from == Scalar::Ptr ||
        from == Scalar::Bool)
        return {};
    handled = true;
    Value v = value(items[0]);
    if (!v)
        return {};
    Value fallback;
    if (call_node.arguments_count() == 2) {
        fallback = value(items[1]);
        if (!fallback)
            return {};
    }
    return bit_operation(name, what, v, fallback, call_node.arguments_count(),
                         from, to);
}

/* the bit builtin what (name before any stdc_ prefix is cut) of the value v
   of type from, as type to; fallback: clzg's and ctzg's second operand
   when count is 2 */
Value Emitter::bit_operation(Name name, Name what, Value v, Value fallback,
                             uint32_t count, Scalar from, Scalar to)
{
    using ::codegen::gen::Binary;
    using ::codegen::gen::Compare;
    using ::codegen::gen::Scalar;
    bool swap = name == "bswapg" || name == "bswap16";
    bool reverse = name.starts_with("bitreverse");
    bool redundant = name == "clrsb" || name == "clrsbl" || name == "clrsbll";
    uint32_t width = ::codegen::gen::scalar_size(from) * 8;
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    Value x = op(Binary::And, b->convert(v, from, Scalar::I64), word(mask));
    Value zero = word(0), one = word(1);
    auto wide = [&](Value flag) {
        return b->convert(flag, Scalar::U32, Scalar::I64);
    };
    auto is_zero = [&](Value y) {
        return wide(b->compare(Compare::Eq, y, zero, false));
    };
    /* y, or other if condition (0 or 1) */
    auto unless = [&](Value condition, Value y, Value other) {
        Value m = op(Binary::Sub, zero, condition);
        Value flipped = op(Binary::Xor, m, word(~uint64_t{0}));
        Value first_operand_12239 = op(Binary::And, y, flipped);
        Value second_operand_12239 = op(Binary::And, other, m);
        return op(Binary::Or, first_operand_12239, second_operand_12239);
    };
    auto leading = [&](Value y) {
        return op(Binary::Sub, count_zeros(vir::Op::Clz, y), word(64 - width));
    };
    auto trailing = [&](Value y) {
        if (width < 64)
            y = op(Binary::Or, y, word(uint64_t{1} << width));
        return count_zeros(vir::Op::Ctz, y);
    };
    auto after = [&](Value y, Value counted_zeros) {
        auto first_operand_12310 = is_zero(y);
        auto second_operand_12310 = op(Binary::Add, counted_zeros, one);
        return unless(first_operand_12310, second_operand_12310, zero);
    };
    Value inverted = op(Binary::Xor, x, word(mask));
    Value made;
    if (swap || reverse) {
        made = x;
        if (reverse) {
            /* neighbouring bits, pairs and nibbles swapped, then bytes */
            const std::array<uint64_t, 3> groups = {
                0x5555555555555555, 0x3333333333333333, 0x0f0f0f0f0f0f0f0f};
            uint32_t shift = 1;
            for (uint64_t group : groups) {
                Value high = op(Binary::And, op(Binary::Shr, made, word(shift)),
                                word(group));
                Value low = op(Binary::Shl, op(Binary::And, made, word(group)),
                               word(shift));
                made = op(Binary::Or, high, low);
                shift *= 2;
            }
        }
        made = op(Binary::Shr, b->bits(vir::Op::Bswap, made), word(64 - width));
    } else if (redundant) {
        /* (the operand's width sign-extended, whatever its signedness) */
        Value s = b->binary(Binary::Shr, op(Binary::Shl, x, word(64 - width)),
                            word(64 - width), true, false);
        Value sign = b->binary(Binary::Shr, s, word(63), true, false);
        Value folded = op(Binary::And, op(Binary::Xor, s, sign), word(mask));
        made = op(Binary::Sub, leading(folded), one);
    } else if (what == "clzg" || what == "leading_zeros") {
        made = leading(x);
    } else if (what == "ctzg" || what == "trailing_zeros") {
        made = trailing(x);
    } else if (what == "leading_ones") {
        made = leading(inverted);
    } else if (what == "trailing_ones") {
        made = trailing(inverted);
    } else if (what == "first_leading_one") {
        made = after(x, leading(x));
    } else if (what == "first_leading_zero") {
        made = after(inverted, leading(inverted));
    } else if (what == "first_trailing_one") {
        made = after(x, trailing(x));
    } else if (what == "first_trailing_zero") {
        made = after(inverted, trailing(inverted));
    } else if (what == "count_ones" || what == "popcountg") {
        made = population(x);
    } else if (what == "count_zeros") {
        made = population(inverted);
    } else if (what == "bit_width") {
        made = op(Binary::Sub, word(width), leading(x));
    } else if (what == "has_single_bit") {
        made = wide(b->compare(Compare::Eq, population(x), one, false));
    } else if (what == "bit_ceil") {
        /* (shifted twice: past the width is 0) */
        Value below = op(Binary::Sub, x, one);
        Value less = op(Binary::Or, below, one);
        Value counted = count_zeros(vir::Op::Clz, less);
        Value top = op(Binary::Sub, word(63), counted);
        Value power = op(Binary::Shl, one, top);
        Value next = op(Binary::Shl, power, one);
        made = unless(wide(b->compare(Compare::Le, x, one, false)), next, one);
    } else if (what == "bit_floor") {
        Value counted = count_zeros(vir::Op::Clz, x);
        Value from_top = op(Binary::Sub, word(63), counted);
        Value top = op(Binary::And, from_top, word(63));
        auto first_operand_12375 = is_zero(x);
        auto second_operand_12375 = op(Binary::Shl, one, top);
        made = unless(first_operand_12375, second_operand_12375, zero);
    } else {
        return refused("a bit builtin");
    }
    if (count == 2)
        made = unless(is_zero(x), made, b->convert(fallback, to, Scalar::I64));
    return b->convert(made, Scalar::I64, to);
}

} // namespace cplusplus::codegen::virbuild
