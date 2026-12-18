/* misc-builtins: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* the one-bit mask of the bits of an object of type t that a scalar, base
   or member holds, at byte base of bits */
bool Emitter::object_bits(QualifiedType t, uint64_t base,
                          OwnedArray<uint8_t> &bits) const
{
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array) {
        uint64_t element = a.size_of_type(k.operand);
        uint64_t size = a.size_of_type(t);
        for (uint64_t at = 0; element && at < size; at += element)
            if (!object_bits(k.operand, base + at, bits))
                return false;
        return true;
    }
    if (k.kind != Type::Kind::ClassType) {
        uint64_t size = a.size_of_type(t);
        /* (x87's long double: ten bytes of its sixteen) */
        if (wide(t) && size == 16 && r.target == vir::Target::X8664linux &&
            k.kind == Type::Kind::Fundamental &&
            k.fundamental == FundamentalType::LongDouble)
            size = 10;
        for (uint64_t i = 0; i < size && base + i < bits.size(); i++)
            bits[base + i] = 0xff;
        return true;
    }
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count)
        return false;
    /* [abi:vtable]: a dynamic class's first word is its virtual table
       pointer */
    if (a.class_of(k.entity).polymorphic())
        for (uint64_t i = 0; i < 8 && base + i < bits.size(); i++)
            bits[base + i] = 0xff;
    const sema::Class walked_class = a.class_of(k.entity);
    for (sema::Base bi : walked_class.bases()) {
        const Entity &base_class = a.entity_table[bi];
        if (!object_bits(base_class.type, base + base_class.details().offset,
                         bits))
            return false;
    }
    const sema::Class walked_class_2 = a.class_of(k.entity);
    for (sema::Field m : walked_class_2.members()) {
        const Entity &member = a.entity_table[m];
        if (member.base_subobject)
            continue;
        if (member.bit_field) {
            uint64_t first = base * 8 + member.details().bit_offset;
            if (!member.name)
                continue;
            for (uint64_t i = first; i < first + member.details().bit_width;
                 i++)
                bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
            continue;
        }
        if (!object_bits(member.type, base + member.details().offset, bits))
            return false;
    }
    return true;
}

/* [ext:clang_builtin_functions] the bits no base or member holds, zeroed */
Value Emitter::clear_padding(const SemanticNode &n)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
    QualifiedType pointee = record(node(item).type).operand;
    uint64_t size = a.size_of_type(pointee);
    OwnedArray<uint8_t> bits;
    bits.resize(static_cast<size_t>(size));
    for (uint8_t &byte : bits)
        byte = 0;
    if (!object_bits(pointee, 0, bits))
        return refused("the padding of a class with virtual bases");
    Value at = value(item);
    if (!at)
        return {};
    for (uint64_t i = 0; i < size; i++) {
        if (bits[i] == 0xff)
            continue;
        Place p = {.address = b->offset(at, static_cast<int64_t>(i)),
                   .scalar = Scalar::U8,
                   .align = 1};
        Value made = b->integer(vir::Type::I32, 0);
        if (bits[i])
            made = b->binary(Binary::And, b->load(p),
                             b->integer(vir::Type::I32, bits[i]), false, false);
        b->store(p, made);
    }
    return {};
}

/* [ext:clang_builtin_functions] NaNs, and the classifications that need
   more than a comparison */
Value Emitter::floating_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    /* (nanl and nansl give a scalar only where long double is double) */
    bool quiet = name == "nan" || name == "nanf" || name == "nanl";
    bool signaling = name == "nans" || name == "nansf" || name == "nansl";
    Scalar to = Scalar::I32;
    if ((quiet || signaling) && call_node.arguments_count() == 1 &&
        scalar_of(n.type, to) && ::codegen::gen::scalar_is_float(to)) {
        if (n.evaluation == Constness::Constant)
            return {};
        bool single = to == Scalar::F32;
        int fraction = 52;
        if (single)
            fraction = 23;
        common::F128U q = 0;
        if (nan_literal(items[0], fraction, signaling, q)) {
            handled = true;
            /* (the bits, not a conversion, which would quiet it) */
            uint64_t payload = static_cast<uint64_t>(q >> (112 - fraction)) &
                               ((uint64_t{1} << fraction) - 1);
            if (single)
                return b->bitcast(
                    b->integer(vir::Type::I32,
                               static_cast<int64_t>(0x7f800000U | payload)),
                    vir::Type::F32);
            return b->bitcast(
                b->integer(vir::Type::I64,
                           static_cast<int64_t>(0x7ff0000000000000 | payload)),
                vir::Type::F64);
        }
        /* (any other string is the library's to read) */
        handled = true;
        SymbolIndex symbol = r.unit.nan_symbol(single);
        if (signaling) {
            /* (libm's nans and nansf read the string) */
            symbol = r.unit.cpu_symbol("nans", 0);
            if (single)
                symbol = r.unit.cpu_symbol("nansf", 0);
        }
        if (!symbol)
            return refused("no nan");
        Value from = value(items[0]);
        if (!from)
            return {};
        Signature call;
        call.result(to);
        call.parameter(Scalar::Ptr);
        return b->call(b->symbol_address(symbol.index), call, &from, 1, to,
                       true);
    }
    if (name == "issignaling" && call_node.arguments_count() == 1)
        return signaling_test(n, handled);
    bool sign = name == "isinf_sign" && call_node.arguments_count() == 1;
    bool classify = name == "fpclassify" && call_node.arguments_count() == 6;
    if (!sign && !classify)
        return {};
    SemanticIndex operand = items[call_node.arguments_count() - 1];
    Scalar from = Scalar::F64;
    if (!scalar_of(node(operand).type, from) ||
        !::codegen::gen::scalar_is_float(from) || !scalar_of(n.type, to))
        return {};
    handled = true;
    /* fpclassify's answers (nan, infinite, normal, subnormal, zero) are
       evaluated first, all of them */
    std::array<Value, 5> answers;
    for (uint32_t i = 0; classify && i < 5; i++) {
        answers[i] = value(items[i]);
        if (!answers[i])
            return {};
    }
    Value v = value(operand);
    if (!v)
        return {};
    vir::Type t = ::codegen::gen::scalar_type(from);
    Value high = b->floating(t, positive_infinity);
    Value low = b->floating(t, -positive_infinity);
    if (sign) {
        Value at_high = b->compare(Compare::Eq, v, high, false);
        Value at_low = b->compare(Compare::Eq, v, low, false);
        return b->convert(b->binary(Binary::Sub, at_high, at_low, false, false),
                          Scalar::I32, to);
    }
    double least = std::numeric_limits<double>::min();
    if (from == Scalar::F32)
        least = std::numeric_limits<float>::min();
    Value zero = b->floating(t, 0);
    Value result = b->slot(4, 4);
    Place place = {.address = result, .scalar = to, .align = 4};
    Label done = b->label();
    auto answer = [&](uint32_t i) {
        b->store(place, answers[i]);
        b->branch(done);
    };
    auto unless_so = [&](Value test, uint32_t i) {
        Label taken = b->label(), next = b->label();
        b->branch_if(test, taken, next);
        b->place(taken);
        answer(i);
        b->place(next);
    };
    unless_so(b->compare(Compare::Eq, v, zero, false), 4);
    unless_so(b->compare(Compare::Ne, v, v, false), 0);
    Value at_high = b->compare(Compare::Eq, v, high, false);
    Value at_low = b->compare(Compare::Eq, v, low, false);
    unless_so(op(Binary::Or, at_high, at_low), 1);
    Value above_least =
        b->compare(Compare::Ge, v, b->floating(t, least), false);
    Value below_least =
        b->compare(Compare::Le, v, b->floating(t, -least), false);
    unless_so(op(Binary::Or, above_least, below_least), 2);
    answer(3);
    b->place(done);
    return b->load(place);
}

/* [ext:clang_builtin_functions] __builtin_issignaling of a float, double or
   long double, from its bits: a NaN whose quiet bit is clear */
Value Emitter::signaling_test(const SemanticNode &n, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
    Wide w = wide_kind(node(item).type);
    Scalar from = Scalar::I32, to = Scalar::I32;
    bool quad = w == Wide::Quad || w == Wide::X87;
    if (!scalar_of(n.type, to) ||
        (!quad && (!scalar_of(node(item).type, from) ||
                   (from != Scalar::F32 && from != Scalar::F64))))
        return {};
    handled = true;
    Value test;
    if (quad) {
        Address x;
        if (!wide_operand(item, x))
            return {};
        Value low = word_at(x, 0), high = word_at(x, 1);
        if (w == Wide::X87) {
            /* the exponent all ones, the integer bit set, the quiet bit
               clear and a payload */
            Value exponent =
                b->compare(Compare::Eq, op(Binary::And, high, word(0x7fff)),
                           word(0x7fff), false);
            Value payload = op(Binary::Sub, low, word(0x8000000000000001));
            test = op(Binary::And, exponent,
                      b->compare(Compare::Lt, payload, word(0x3fffffffffffffff),
                                 false));
        } else {
            Value rest =
                b->convert(b->compare(Compare::Ne, low, word(0), false),
                           Scalar::I32, Scalar::U64);
            Value bits =
                op(Binary::Or, op(Binary::And, high, word(~uint64_t{0} >> 1)),
                   rest);
            test = b->compare(Compare::Lt,
                              op(Binary::Sub, bits, word(0x7fff000000000001)),
                              word(0x00007fffffffffff), false);
        }
    } else {
        Value v = value(item);
        if (!v)
            return {};
        vir::Type t = vir::Type::I64;
        uint64_t magnitude = ~uint64_t{0} >> 1, first = 0x7ff0000000000001;
        uint64_t count = 0x0007ffffffffffff;
        if (from == Scalar::F32) {
            t = vir::Type::I32;
            magnitude = 0x7fffffff;
            first = 0x7f800001;
            count = 0x003fffff;
        }
        auto of = [&](uint64_t c) {
            return b->integer(t, static_cast<int64_t>(c));
        };
        auto first_operand_13189 = b->bitcast(v, t);
        auto second_operand_13189 = of(magnitude);
        Value bits = op(Binary::And, first_operand_13189, second_operand_13189);
        test = b->compare(Compare::Lt, op(Binary::Sub, bits, of(first)),
                          of(count), false);
    }
    return b->convert(test, Scalar::I32, to);
}

/* [ext:gnu_library_builtins] a classification of a long double, from its
   bits */
Value Emitter::wide_class_test(const SemanticNode &n, WideClass test_for,
                               bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
    Wide w = wide_kind(node(item).type);
    Scalar to = Scalar::I32;
    if ((w != Wide::Quad && w != Wide::X87) || !scalar_of(n.type, to))
        return {};
    handled = true;
    Address x;
    if (!wide_operand(item, x))
        return {};
    return wide_class_of(x, w, test_for, to);
}

/* the test of one class on a long double already evaluated into x */
Value Emitter::wide_class_of(const Address &x, Wide w, WideClass test_for,
                             Scalar to)
{
    Value low = word_at(x, 0), high = word_at(x, 1);
    uint64_t exponent = 0x7fff000000000000, magnitude = ~uint64_t{0} >> 1;
    uint64_t sign = uint64_t{1} << 63;
    if (w == Wide::X87) {
        exponent = magnitude = 0x7fff;
        sign = 0x8000;
    }
    auto is = [&](Compare c, Value v, uint64_t with) {
        return b->compare(c, v, word(with), false);
    };
    Value rest = op(Binary::Or, low, op(Binary::And, high, word(magnitude)));
    Value top = op(Binary::And, high, word(exponent));
    Value all_ones = is(Compare::Eq, top, exponent);
    /* the fraction's bits (x87: without the integer bit it keeps) */
    Value fraction =
        op(Binary::Or, low, op(Binary::And, high, word(0x0000ffffffffffff)));
    if (w == Wide::X87)
        fraction = op(Binary::Shl, low, word(1));
    Value test;
    switch (test_for) {
    case WideClass::Zero:
        test = is(Compare::Eq, rest, 0);
        break;
    case WideClass::Subnormal: {
        Value no_exponent = is(Compare::Eq, top, 0);
        Value some_bits = is(Compare::Ne, rest, 0);
        test = op(Binary::And, no_exponent, some_bits);
        /* (x87: a subnormal's integer bit is 0) */
        if (w == Wide::X87)
            test = op(Binary::And, test,
                      b->compare(Compare::Ge, low, word(0), true));
        break;
    }
    case WideClass::Normal: {
        Value some_exponent = is(Compare::Ne, top, 0);
        Value not_all_ones = is(Compare::Ne, top, exponent);
        test = op(Binary::And, some_exponent, not_all_ones);
        break;
    }
    case WideClass::Nan: {
        Value some_fraction = is(Compare::Ne, fraction, 0);
        test = op(Binary::And, all_ones, some_fraction);
        break;
    }
    case WideClass::Infinite: {
        Value no_fraction = is(Compare::Eq, fraction, 0);
        test = op(Binary::And, all_ones, no_fraction);
        break;
    }
    case WideClass::Finite:
        test = is(Compare::Ne, top, exponent);
        break;
    case WideClass::Negative:
        test = is(Compare::Ne, op(Binary::And, high, word(sign)), 0);
        break;
    }
    return b->convert(test, Scalar::I32, to);
}

/* __builtin_clzg, _ctzg and _popcountg of an __int128 */
Value Emitter::wide_count(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    bool leading = name == "clzg", trailing = name == "ctzg";
    if (!(leading || trailing || name == "popcountg") ||
        !call_node.arguments_count() ||
        !is_int128(wide_kind(node(items[0]).type)))
        return {};
    Scalar to = Scalar::I32;
    if (!scalar_of(n.type, to))
        return {};
    handled = true;
    Address x;
    if (!wide_operand(items[0], x))
        return {};
    Value low = word_at(x, 0), high = word_at(x, 1);
    Value made;
    if (!leading && !trailing) {
        Value first_operand_13220 = population(low);
        Value second_operand_13220 = population(high);
        made = op(Binary::Add, first_operand_13220, second_operand_13220);
    } else {
        Value first = low, second = high;
        vir::Op bit = vir::Op::Ctz;
        if (leading) {
            first = high;
            second = low;
            bit = vir::Op::Clz;
        }
        Value none =
            op(Binary::Sub, word(0),
               b->convert(b->compare(Compare::Eq, first, word(0), false),
                          Scalar::U32, Scalar::I64));
        Value counted_first = count_zeros(bit, first);
        Value counted_second = count_zeros(bit, second);
        Value second_part = op(Binary::And, counted_second, none);
        made = op(Binary::Add, counted_first, second_part);
    }
    Value result = b->convert(made, Scalar::I64, to);
    if (call_node.arguments_count() != 2)
        return result;
    /* the second operand is the answer for zero */
    Value place = b->slot(4, 4);
    Place at = {.address = place, .scalar = to, .align = 4};
    Value fallback = value(items[1]);
    if (!fallback)
        return {};
    b->store(at, result);
    Label zero = b->label(), done = b->label();
    b->branch_if(
        b->compare(Compare::Eq, op(Binary::Or, low, high), word(0), false),
        zero, done);
    b->place(zero);
    b->store(at, fallback);
    b->branch(done);
    b->place(done);
    return b->load(at);
}

/* [ext:clang_builtin_functions] the coroutine frame's resume and destroy
   functions are its first two pointers, the resume one null once done, and
   the promise follows them at its own alignment */
Value Emitter::coroutine_builtin(const SemanticNode &n, Name name)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    if (name == "coro_noop") {
        uint32_t frame = 0, function = 0;
        if (!r.unit.noop_coroutine(&frame, &function))
            return refused("a no-operation coroutine");
        return b->symbol_address(frame);
    }
    if (!call_node.arguments_count())
        return refused("a coroutine builtin");
    Value handle = value(items[0]);
    if (!handle)
        return {};
    if (name == "coro_done") {
        Value resume =
            b->load({.address = handle, .scalar = Scalar::Ptr, .align = 8});
        return b->compare(Compare::Eq, resume, b->integer(vir::Type::Ptr, 0),
                          false);
    }
    if (name == "coro_resume" || name == "coro_destroy") {
        Value from = handle;
        if (name == "coro_destroy")
            from = b->offset(handle, 8);
        Value code =
            b->load({.address = from, .scalar = Scalar::Ptr, .align = 8});
        Signature call;
        call.parameter(Scalar::Ptr);
        b->call(code, call, &handle, 1, Scalar::I64, false);
        return {};
    }
    if (name == "coro_promise" && call_node.arguments_count() == 3 &&
        node(items[1]).evaluation == Constness::Constant &&
        node(items[2]).evaluation == Constness::Constant) {
        uint64_t align = node(items[1]).value;
        uint64_t offset = 16;
        common::keep_max(offset, align);
        auto move = static_cast<int64_t>(offset);
        if (node(items[2]).value)
            move = -move;
        return b->offset(handle, move);
    }
    return refused("a coroutine builtin");
}

/* the builtins the C lowering's records answer */
Value Emitter::target_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    if (name == "thread_pointer" && !call_node.arguments_count()) {
        handled = true;
        uint32_t statement = 0;
        if (!r.unit.thread_pointer_asm(&statement))
            return refused("the thread pointer of this target");
        /* one register output, x0 or rax, no inputs or clobbers */
        const std::array<uint32_t, 5> words = {
            1, 0, static_cast<uint32_t>(AsmKind::Register) << 16, 1, 0};
        return b->inline_assembly(statement, words.data(), words.size(),
                                  vir::Type::Ptr);
    }
    /* __builtin_arm_rsr64("REG"): mrs of the register a string literal names,
       as clang's llvm.read_register */
    if (name == "arm_rsr64" && call_node.arguments_count() == 1 &&
        r.target != vir::Target::X8664linux) {
        SemanticIndex literal =
            a.semantics.nodes(call_node.arguments_first())[0];
        while (node(literal).kind == SemanticNode::Kind::Conversion)
            literal =
                node(literal).as<SemanticNode::Kind::Conversion>().operand();
        std::array<char, 64> text = {};
        bool ok = node(literal).kind == SemanticNode::Kind::StringLiteral &&
                  asm_string(node(literal).at, text.data(), text.size()) &&
                  text[0];
        for (size_t i = 0; ok && text[i]; i++)
            ok = (text[i] >= 'a' && text[i] <= 'z') ||
                 (text[i] >= 'A' && text[i] <= 'Z') ||
                 (text[i] >= '0' && text[i] <= '9') || text[i] == '_';
        if (!ok)
            return refused("a system register that is not a name");
        handled = true;
        uint32_t statement = 0;
        if (!r.unit.system_register_asm(text.data(), &statement))
            return refused("a system register of this target");
        const std::array<uint32_t, 5> words = {
            1, 0, static_cast<uint32_t>(AsmKind::Register) << 16, 1, 0};
        return b->inline_assembly(statement, words.data(), words.size(),
                                  vir::Type::I64);
    }
    /* the pointer a result returned in memory is made at, else null */
    if (name == "vcc_result_address" && !call_node.arguments_count()) {
        handled = true;
        /* (inside an always_inline function, its own result's object) */
        if (!inlined.empty()) {
            if (inlined.back().in_object)
                return inlined.back().result.address;
            return constant(Scalar::Ptr, 0);
        }
        if (result_object.id)
            return result_object;
        return constant(Scalar::Ptr, 0);
    }
    /* __builtin_setjmp and __builtin_longjmp (whose second argument is 1) */
    if (name == "setjmp" && call_node.arguments_count() == 1) {
        handled = true;
        Value buffer = value(a.semantics.nodes(call_node.arguments_first())[0]);
        if (!buffer)
            return {};
        return b->set_jump(buffer);
    }
    if (name == "longjmp" && call_node.arguments_count() == 2) {
        handled = true;
        NodeList items = a.semantics.nodes(call_node.arguments_first());
        Value buffer = value(items[0]);
        if (!buffer || !value(items[1]))
            return {};
        b->long_jump(buffer);
        return constant(Scalar::I32, 0);
    }
    if (name == "clear_padding" && call_node.arguments_count() == 1) {
        handled = true;
        return clear_padding(n);
    }
    if ((name == "object_size" || name == "dynamic_object_size") &&
        call_node.arguments_count() == 2) {
        Scalar to = Scalar::U64;
        uint64_t size = 0;
        if (n.evaluation == Constness::Constant || !scalar_of(n.type, to))
            return {};
        handled = true;
        uint64_t mode_value = 4;
        (void)small_constant(a.semantics.nodes(call_node.arguments_first())[1],
                             mode_value);
        if (r.unit.object_size(n, &size) ||
            object_bound_size(a.semantics.nodes(call_node.arguments_first())[0],
                              static_cast<unsigned>(mode_value), size) ||
            object_remaining(a.semantics.nodes(call_node.arguments_first())[0],
                             (mode_value & 1) != 0, size))
            return constant(to, size);
        /* [ext:clang_builtin_functions] not known (a parameter's pointer):
           the largest size, or 0 for the minimum of types 2 and 3; the
           arguments are not evaluated */
        uint64_t kind_value = 0;
        if (!small_constant(a.semantics.nodes(call_node.arguments_first())[1],
                            kind_value))
            return refused("an object size of an unknown kind");
        if (kind_value & 2)
            return constant(to, 0);
        return constant(to, ~uint64_t{0});
    }
    return {};
}

/* the value of a constant expression of integers, comparisons and sums
   ([expr.const]): glibc's `__USE_FORTIFY_LEVEL > 1`; false: another form */
bool Emitter::small_constant(SemanticIndex index, uint64_t &value) const
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Constant) {
        value = n.as<SemanticNode::Kind::Constant>().constant();
        return true;
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s) || ::codegen::gen::scalar_is_float(s) ||
        s == Scalar::Ptr || ::codegen::gen::scalar_size(s) > 8)
        return false;
    /* [conv.integral]: the value in the type's width and signedness */
    auto fit = [&](uint64_t v, Scalar t) {
        unsigned bits = 8 * ::codegen::gen::scalar_size(t);
        if (bits < 64)
            v &= (uint64_t{1} << bits) - 1;
        if (bits < 64 && ::codegen::gen::scalar_is_signed(t) &&
            (v >> (bits - 1) & 1))
            v |= ~uint64_t{0} << bits;
        return v;
    };
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::Integral) {
        uint64_t from = 0;
        if (!small_constant(n.as<SemanticNode::Kind::Conversion>().operand(),
                            from))
            return false;
        value = fit(from, s);
        return true;
    }
    if (n.kind != SemanticNode::Kind::Binary)
        return false;
    uint64_t left = 0, right = 0;
    if (!small_constant(n.as<SemanticNode::Kind::Binary>().left(), left) ||
        !small_constant(n.as<SemanticNode::Kind::Binary>().right(), right))
        return false;
    /* (the operands have the common type [expr.arith.conv]: compare in it) */
    Scalar common = Scalar::I64;
    if (!scalar_of(node(n.as<SemanticNode::Kind::Binary>().left()).type,
                   common) ||
        ::codegen::gen::scalar_is_float(common) || common == Scalar::Ptr)
        return false;
    left = fit(left, common);
    right = fit(right, common);
    bool is_signed = ::codegen::gen::scalar_is_signed(common);
    auto l = static_cast<int64_t>(left), r2 = static_cast<int64_t>(right);
    auto less = [&] {
        if (is_signed)
            return l < r2;
        return left < right;
    };
    switch (preprocessing_op_or_punc_primary(n.operator_token())) {
    case PreprocessingOpOrPunc::Greater:
        value = !less() && left != right;
        return true;
    case PreprocessingOpOrPunc::GreaterEqual:
        value = !less();
        return true;
    case PreprocessingOpOrPunc::Less:
        value = less();
        return true;
    case PreprocessingOpOrPunc::LessEqual:
        value = less() || left == right;
        return true;
    case PreprocessingOpOrPunc::EqualEqual:
        value = left == right;
        return true;
    case PreprocessingOpOrPunc::ExclamationEqual:
        value = left != right;
        return true;
    case PreprocessingOpOrPunc::Plus:
        value = fit(left + right, s);
        return true;
    default:
        return false;
    }
}

/* [ext:clang_builtin_functions] a trailing array member is a flexible
   array member for object sizes as -fstrict-flex-arrays says: level 0 any
   bound, 1 up to one element, 2 none but zero; an incomplete one always */
/* offset += count * step, refused where it would leave a range no object
   has (2^31 of each factor keeps the sum of such in int64_t) */
bool Emitter::scaled_offset(uint64_t count, uint64_t step, int64_t &offset)
{
    constexpr uint64_t limit = uint64_t{1} << 31;
    if (count > limit || step > limit)
        return false;
    auto moved = static_cast<int64_t>(count * step);
    if (offset > (int64_t{1} << 62) || offset < -(int64_t{1} << 62))
        return false;
    offset += moved;
    return true;
}

bool Emitter::flexible_member(sema::Field member) const
{
    const Entity &m = a.entity_table[member];
    QualifiedType t = m.type;
    if (record(t).kind != Type::Kind::Array)
        return false;
    EntityIndex last;
    const sema::Class held_class = m.enclosing.to_class();
    for (sema::Field k : held_class.members())
        if (!a.entity_table[k].base_subobject)
            last = k;
    if (last != member)
        return false;
    const struct Type &array = record(t);
    if (!array.bound_known)
        return true;
    int level = r.unit.strict_flex_arrays();
    return level == 0 || (level == 1 && array.bound <= 1) ||
           (level == 2 && array.bound == 0);
}

bool Emitter::lvalue_bound(SemanticIndex index, ObjectBound &bound,
                           unsigned mode, unsigned depth) const
{
    if (depth > 64)
        return false;
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Entity: {
        if (n.op ||
            a.entity_table[n.declared_a()].kind != Entity::Kind::Variable)
            return false;
        QualifiedType declared = a.entity_table[n.declared_a()].type;
        QualifiedType to;
        if (referee_of(declared, to))
            return false;
        uint64_t size = a.size_of_type(declared);
        if (size == 0)
            return false;
        bound = {.whole = static_cast<int64_t>(size),
                 .sub = static_cast<int64_t>(size),
                 .offset = 0,
                 .storage = true,
                 .storage_type = declared};
        return true;
    }
    case SemanticNode::Kind::Member: {
        auto member_node = n.as<SemanticNode::Kind::Member>();
        const Entity &m = a.entity_table[n.declared_b()];
        QualifiedType referent;
        /* (a reference member designates its referent, not storage of the
           enclosing object) */
        if (m.bit_field || referee_of(m.type, referent))
            return false;
        bool flexible = flexible_member(n.field_b());
        uint64_t size = a.size_of_type(m.type);
        if (!lvalue_bound(member_node.object(), bound, mode, depth + 1)) {
            /* the array's declared bound does not depend on the unknown
               enclosing allocation */
            const struct Type &t = record(m.type);
            if (t.kind != Type::Kind::Array || !t.bound_known ||
                (flexible && mode != 3))
                return false;
            bound = {.whole = -1,
                     .sub = static_cast<int64_t>(size),
                     .offset = 0,
                     .storage = true,
                     .storage_type = m.type};
            return true;
        }
        bound.offset += static_cast<int64_t>(m.details().offset);
        bool complete = record(m.type).kind != Type::Kind::Array ||
                        record(m.type).bound_known;
        if (mode == 3 || !flexible || (bound.storage && complete))
            bound.sub = bound.offset + static_cast<int64_t>(size);
        bound.storage = true;
        bound.storage_type = m.type;
        return true;
    }
    case SemanticNode::Kind::Subscript: {
        auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
        /* (the node holds the pointer operand first, however it was written) */
        SemanticIndex base = subscript_node.base();
        SemanticIndex element = subscript_node.index();
        uint64_t value = 0;
        if (!pointer_bound(base, bound, mode, depth + 1) ||
            !small_constant(element, value) ||
            record(node(base).type).kind != Type::Kind::Pointer)
            return false;
        uint64_t step = a.size_of_type(record(node(base).type).operand);
        if (!scaled_offset(value, step, bound.offset))
            return false;
        Type::Kind selected = record(n.type).kind;
        if ((selected == Type::Kind::ClassType ||
             selected == Type::Kind::Array) &&
            bound.storage) {
            QualifiedType held = bound.storage_type;
            if (record(held).kind == Type::Kind::Array)
                held = record(held).operand;
            if (held.unqualified() == n.type.unqualified())
                bound.sub =
                    bound.offset + static_cast<int64_t>(a.size_of_type(n.type));
        }
        if (bound.storage &&
            record(bound.storage_type).kind == Type::Kind::Array)
            bound.storage_type = record(bound.storage_type).operand;
        return true;
    }
    case SemanticNode::Kind::Indirection:
        return pointer_bound(n.as<SemanticNode::Kind::Indirection>().operand(),
                             bound, mode, depth + 1);
    default:
        return false;
    }
}

bool Emitter::pointer_bound(SemanticIndex index, ObjectBound &bound,
                            unsigned mode, unsigned depth) const
{
    if (depth > 64)
        return false;
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Address:
        return lvalue_bound(n.as<SemanticNode::Kind::Address>().operand(),
                            bound, mode, depth + 1);
    case SemanticNode::Kind::Conversion: {
        SemanticIndex operand =
            n.as<SemanticNode::Kind::Conversion>().operand();
        if (n.conversion() == ConversionKind::ArrayToPointer)
            return lvalue_bound(operand, bound, mode, depth + 1);
        if (record(n.type).kind != Type::Kind::Pointer ||
            n.conversion() == ConversionKind::LvalueToRvalue ||
            record(node(operand).type).kind != Type::Kind::Pointer ||
            !pointer_bound(operand, bound, mode, depth + 1))
            return false;
        /* [conv.ptr]/3: a non-virtual base is at its offset in the derived
           object */
        if (n.conversion() == ConversionKind::DerivedToBase ||
            n.conversion() == ConversionKind::BaseToDerived) {
            const Entity &base = a.entity_table[n.declared_b()];
            if (base.virtual_base)
                return false;
            auto moved = static_cast<int64_t>(base.details().offset);
            if (n.conversion() == ConversionKind::BaseToDerived)
                moved = -moved;
            bound.offset += moved;
        }
        /* a pointer cast to another record: the subobject is the object */
        QualifiedType target = record(n.type).operand;
        if (record(target).kind == Type::Kind::ClassType) {
            QualifiedType held = bound.storage_type;
            if (bound.storage && record(held).kind == Type::Kind::Array)
                held = record(held).operand;
            if (!bound.storage || held.unqualified() != target.unqualified()) {
                bound.sub = bound.whole;
                bound.storage = false;
            }
        }
        return true;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = n.as<SemanticNode::Kind::Binary>();
        PreprocessingOpOrPunc op = n.operator_token();
        if ((op != PreprocessingOpOrPunc::Plus &&
             op != PreprocessingOpOrPunc::Minus) ||
            record(n.type).kind != Type::Kind::Pointer)
            return false;
        uint64_t value = 0;
        SemanticIndex pointer = binary_node.left();
        SemanticIndex count = binary_node.right();
        /* (n + p is p + n) */
        if (op == PreprocessingOpOrPunc::Plus &&
            record(node(pointer).type).kind != Type::Kind::Pointer)
            std::swap(pointer, count);
        if (!small_constant(count, value) ||
            !pointer_bound(pointer, bound, mode, depth + 1))
            return false;
        uint64_t step = a.size_of_type(record(n.type).operand);
        if (op == PreprocessingOpOrPunc::Minus) {
            int64_t delta = 0;
            if (!scaled_offset(value, step, delta))
                return false;
            bound.offset -= delta;
            return true;
        }
        return scaled_offset(value, step, bound.offset);
    }
    default:
        return false;
    }
}

bool Emitter::object_bound_size(SemanticIndex pointer, unsigned mode,
                                uint64_t &size) const
{
    ObjectBound bound;
    if (mode > 3 || !pointer_bound(pointer, bound, mode, 0))
        return false;
    int64_t end = bound.whole;
    if ((mode & 1) && (bound.whole < 0 || bound.sub < bound.whole))
        end = bound.sub;
    if (end < 0)
        return false;
    size = 0;
    if (bound.offset >= 0 && bound.offset <= end)
        size = static_cast<uint64_t>(end - bound.offset);
    return true;
}

/* __builtin_object_size of a pointer into a variable: the bytes from it to
   the end of the object, through array decay, pointer casts and a constant
   offset ([ext:clang_builtin_functions]); false: not such a form */
/* the variable a member or constant-subscript lvalue lies in and its byte
   offset there ([ext:clang_builtin_functions]); false: another form */
bool Emitter::designated_offset(SemanticIndex index, EntityIndex &root,
                                uint64_t &offset) const
{
    const SemanticNode &n = node(index);
    QualifiedType to;
    switch (n.kind) {
    case SemanticNode::Kind::Entity:
        if (n.op ||
            a.entity_table[n.declared_a()].kind != Entity::Kind::Variable ||
            referee_of(a.entity_table[n.declared_a()].type, to))
            return false;
        root = n.entity_a();
        offset = 0;
        return true;
    case SemanticNode::Kind::Member: {
        auto member = n.as<SemanticNode::Kind::Member>();
        const Entity &field = a.entity_table[member.member()];
        /* (a reference member designates its referent, not storage here) */
        if (field.kind != Entity::Kind::Variable || field.bit_field ||
            referee_of(field.type, to))
            return false;
        if (!designated_offset(member.object(), root, offset))
            return false;
        offset += field.details().offset;
        return true;
    }
    case SemanticNode::Kind::Subscript: {
        auto element = n.as<SemanticNode::Kind::Subscript>();
        /* (the array operand decayed to a pointer) */
        SemanticIndex array = element.base();
        while (node(array).kind == SemanticNode::Kind::Conversion &&
               node(array).conversion() != ConversionKind::LvalueToRvalue)
            array = node(array).as<SemanticNode::Kind::Conversion>().operand();
        if (record(node(array).type).kind != Type::Kind::Array ||
            node(element.index()).kind != SemanticNode::Kind::Constant ||
            !designated_offset(array, root, offset))
            return false;
        offset += node(element.index()).value * a.size_of_type(n.type);
        return true;
    }
    default:
        return false;
    }
}

/* __builtin_object_size of the address of a member or element: the bytes
   from it to the end of the variable (types 0 and 2) or of the subobject
   it is (1 and 3) */
bool Emitter::member_remaining(SemanticIndex lvalue, bool closest,
                               uint64_t &remaining) const
{
    EntityIndex root = {};
    uint64_t offset = 0;
    if (!designated_offset(lvalue, root, offset))
        return false;
    /* (the closest subobject's extent is object_bound_size's: the element's
       size is not the bytes left in its array) */
    if (closest)
        return false;
    uint64_t whole = a.size_of_type(a.entity_table[root].type);
    if (offset > whole)
        return false;
    remaining = whole - offset;
    return true;
}

bool Emitter::object_remaining(SemanticIndex index, bool closest,
                               uint64_t &remaining) const
{
    const SemanticNode &n = node(index);
    QualifiedType to;
    switch (n.kind) {
    case SemanticNode::Kind::Conversion:
        /* (array decay and pointer conversions: the same address) */
        if (record(n.type).kind != Type::Kind::Pointer ||
            n.conversion() == ConversionKind::LvalueToRvalue)
            return false;
        return object_remaining(
            n.as<SemanticNode::Kind::Conversion>().operand(), closest,
            remaining);
    case SemanticNode::Kind::Member:
    case SemanticNode::Kind::Subscript:
        /* (an array member or element, decayed) */
        if (record(n.type).kind != Type::Kind::Array)
            return false;
        return member_remaining(index, closest, remaining);
    case SemanticNode::Kind::Address:
    case SemanticNode::Kind::Entity: {
        SemanticIndex object = index;
        if (n.kind == SemanticNode::Kind::Address)
            object = n.as<SemanticNode::Kind::Address>().operand();
        const SemanticNode &x = node(object);
        if (x.kind == SemanticNode::Kind::Member ||
            x.kind == SemanticNode::Kind::Subscript)
            return member_remaining(object, closest, remaining);
        if (x.kind != SemanticNode::Kind::Entity || x.op ||
            a.entity_table[x.declared_a()].kind != Entity::Kind::Variable)
            return false;
        QualifiedType declared = a.entity_table[x.declared_a()].type;
        if (referee_of(declared, to))
            return false;
        /* (a pointer variable's own bytes are not what it points to) */
        if (n.kind == SemanticNode::Kind::Entity &&
            record(declared).kind != Type::Kind::Array)
            return false;
        remaining = a.size_of_type(declared);
        return remaining != 0;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = n.as<SemanticNode::Kind::Binary>();
        if (n.operator_token() != PreprocessingOpOrPunc::Plus ||
            node(binary_node.right()).kind != SemanticNode::Kind::Constant ||
            record(n.type).kind != Type::Kind::Pointer)
            return false;
        uint64_t step = a.size_of_type(record(n.type).operand);
        uint64_t offset = node(binary_node.right()).value * step;
        if (!object_remaining(binary_node.left(), closest, remaining) ||
            offset > remaining)
            return false;
        remaining -= offset;
        return true;
    }
    default:
        return false;
    }
}

} // namespace cplusplus::codegen::virbuild
