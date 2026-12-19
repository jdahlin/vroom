/* assignment: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* a _Complex long double: two wide objects, each part initialized as one;
   the values the C lowering builds from a pair, and the conjugate */
bool Emitter::complex_wide_initialize(const Address &x, QualifiedType t,
                                      SemanticIndex init, bool &handled)
{
    const SemanticNode &n = node(init);
    QualifiedType element = record(t).operand;
    Wide w = wide_kind(element);
    uint64_t size = a.size_of_type(element);
    Address imaginary = {.at = b->offset(x.at, static_cast<int64_t>(size)),
                         .align = align_at(x.align, size)};
    handled = true;
    switch (n.kind) {
    case SemanticNode::Kind::ComplexValue: {
        auto complex_value_node = n.as<SemanticNode::Kind::ComplexValue>();
        return initialize(x, element, complex_value_node.real()) &&
               initialize(imaginary, element, complex_value_node.imaginary());
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        /* the conjugate: the imaginary part's sign flipped */
        if (n.op != 2)
            return refuse("a complex value");
        Address from;
        if (!object_bytes(complex_part_node.operand(), from))
            return false;
        Address from_imaginary = {
            .at = b->offset(from.at, static_cast<int64_t>(size)),
            .align = align_at(from.align, size)};
        copy_object(x, from, element);
        copy_object(imaginary, from_imaginary, element);
        uint64_t sign = uint64_t{1} << 63;
        if (w == Wide::X87)
            sign = 0x8000;
        store_words(imaginary, word_at(imaginary, 0),
                    op(Binary::Xor, word_at(imaginary, 1), word(sign)));
        return true;
    }
    case SemanticNode::Kind::Zero:
    case SemanticNode::Kind::Call:
    case SemanticNode::Kind::Comma:
    case SemanticNode::Kind::Conditional:
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer:
    case SemanticNode::Kind::VaArg:
        handled = false;
        return false;
    case SemanticNode::Kind::Conversion:
        if (n.conversion() == ConversionKind::LvalueToRvalue &&
            !node(n.as<SemanticNode::Kind::Conversion>().operand())
                 .type.cv()
                 .has(cv_volatile)) {
            handled = false;
            return false;
        }
        /* [conv.double] of each part: the operand evaluated once, as bytes;
           a part widened from a scalar, or converted from another wide */
        if (n.conversion() == ConversionKind::Floating &&
            complex(
                node(n.as<SemanticNode::Kind::Conversion>().operand()).type)) {
            SemanticIndex operand =
                n.as<SemanticNode::Kind::Conversion>().operand();
            QualifiedType source = record(node(operand).type).operand;
            uint64_t from_size = a.size_of_type(source);
            Address bytes;
            if (!object_bytes(operand, bytes))
                return false;
            Address from_imaginary = {
                .at = b->offset(bytes.at, static_cast<int64_t>(from_size)),
                .align = align_at(bytes.align, from_size)};
            if (wide(source)) {
                Wide from = wide_kind(source);
                return wide_convert(x, w, bytes, from) &&
                       wide_convert(imaginary, w, from_imaginary, from);
            }
            Scalar from = Scalar::I64;
            if (!scalar_of(source, from))
                return refuse("a complex of a part that is not a scalar");
            Value re = b->load(
                {.address = bytes.at, .scalar = from, .align = bytes.align});
            Value im = b->load({.address = from_imaginary.at,
                                .scalar = from,
                                .align = from_imaginary.align});
            return wide_from_scalar(x, w, re, from) &&
                   wide_from_scalar(imaginary, w, im, from);
        }
        return refuse("a conversion to a complex long double");
    default:
        return refuse("a complex long double value");
    }
}

bool Emitter::complex_initialize(const Address &x, QualifiedType t,
                                 SemanticIndex init, bool &handled)
{
    const SemanticNode &n = node(init);
    QualifiedType element = record(t).operand;
    Scalar s = Scalar::I64;
    if (wide(element))
        return complex_wide_initialize(x, t, init, handled);
    scalar_of(element, s);
    uint64_t size = a.size_of_type(element);
    Place real = {.address = x.at, .scalar = s, .align = x.align};
    auto second = [&]() {
        return Place{.address = b->offset(x.at, static_cast<int64_t>(size)),
                     .scalar = s,
                     .align = align_at(x.align, size)};
    };
    handled = true;
    switch (n.kind) {
    case SemanticNode::Kind::ComplexValue: {
        auto complex_value_node = n.as<SemanticNode::Kind::ComplexValue>();
        Value re = value(complex_value_node.real());
        if (!re)
            return false;
        Value im = value(complex_value_node.imaginary());
        if (!im)
            return false;
        b->store(real, re);
        b->store(second(), im);
        return true;
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        /* the conjugate */
        if (n.op != 2)
            return refuse("a complex value");
        Address from;
        if (!object_bytes(complex_part_node.operand(), from))
            return false;
        Value re =
            b->load({.address = from.at, .scalar = s, .align = from.align});
        Value im =
            b->load({.address = b->offset(from.at, static_cast<int64_t>(size)),
                     .scalar = s,
                     .align = align_at(from.align, size)});
        b->store(real, re);
        b->store(second(), b->negate(im));
        return true;
    }
    case SemanticNode::Kind::Binary:
        return complex_binary(x, t, n);
    case SemanticNode::Kind::Zero:
    case SemanticNode::Kind::Call:
    case SemanticNode::Kind::Comma:
    case SemanticNode::Kind::Conditional:
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer:
    case SemanticNode::Kind::VaArg:
        handled = false;
        return false;
    case SemanticNode::Kind::Conversion:
        if (n.conversion() == ConversionKind::LvalueToRvalue &&
            !node(n.as<SemanticNode::Kind::Conversion>().operand())
                 .type.cv()
                 .has(cv_volatile)) {
            handled = false;
            return false;
        }
        /* [conv.double] of each part: the operand evaluated once, as bytes */
        if (n.conversion() == ConversionKind::Floating &&
            complex(
                node(n.as<SemanticNode::Kind::Conversion>().operand()).type)) {
            SemanticIndex operand =
                n.as<SemanticNode::Kind::Conversion>().operand();
            QualifiedType source = record(node(operand).type).operand;
            Scalar from = Scalar::I64;
            if (!scalar_of(source, from))
                return refuse("a complex of a part that is not a scalar");
            uint64_t from_size = a.size_of_type(source);
            Address bytes;
            if (!object_bytes(operand, bytes))
                return false;
            Value re = b->load(
                {.address = bytes.at, .scalar = from, .align = bytes.align});
            Value im = b->load({.address = b->offset(
                                    bytes.at, static_cast<int64_t>(from_size)),
                                .scalar = from,
                                .align = align_at(bytes.align, from_size)});
            b->store(real, b->convert(re, from, s));
            b->store(second(), b->convert(im, from, s));
            return true;
        }
        return refuse("a conversion to a complex");
    default:
        return refuse("a complex value");
    }
}

bool Emitter::complex_binary(const Address &x, QualifiedType t,
                             const SemanticNode &n)
{
    QualifiedType element = record(t).operand;
    Scalar s = Scalar::I64;
    if (wide(element))
        return refuse("arithmetic on a complex long double");
    scalar_of(element, s);
    auto size = static_cast<int64_t>(a.size_of_type(element));
    /* each operand's real and imaginary part, the left first */
    std::array<Value, 4> parts;
    std::array<SemanticIndex, 2> operands = {n.children()[0], n.children()[1]};
    /* initializing an operand can add nodes, which moves n */
    auto written = static_cast<PreprocessingOpOrPunc>(n.op);
    for (size_t i = 0; i < 2; i++) {
        Address made = temporary_object(unqualified(t));
        if (!initialize(made, unqualified(t), operands[i]))
            return false;
        parts[2 * i] =
            b->load({.address = made.at, .scalar = s, .align = made.align});
        parts[2 * i + 1] = b->load(
            {.address = b->offset(made.at, size),
             .scalar = s,
             .align = align_at(made.align, static_cast<uint64_t>(size))});
    }
    Place real = {.address = x.at, .scalar = s, .align = x.align};
    Place imaginary = {.address = b->offset(x.at, size),
                       .scalar = s,
                       .align = align_at(x.align, static_cast<uint64_t>(size))};
    auto op = preprocessing_op_or_punc_primary(written);
    if (op == PreprocessingOpOrPunc::Plus ||
        op == PreprocessingOpOrPunc::Minus) {
        Binary k = Binary::Add;
        if (op == PreprocessingOpOrPunc::Minus)
            k = Binary::Sub;
        b->store(real, b->binary(k, parts[0], parts[2], true, false));
        b->store(imaginary, b->binary(k, parts[1], parts[3], true, false));
        return true;
    }
    if (op != PreprocessingOpOrPunc::Star && op != PreprocessingOpOrPunc::Slash)
        return refuse("a complex operator other than + - * /");
    /* clang calls the helper for a quotient, and for a product whose plain
       formula gives NaN in both parts; the helper's result is the same
       either way */
    bool single = s == Scalar::F32;
    Runtime h = Runtime::Muldc3;
    if (op == PreprocessingOpOrPunc::Star && single)
        h = Runtime::Mulsc3;
    else if (op == PreprocessingOpOrPunc::Slash && single)
        h = Runtime::Divsc3;
    else if (op == PreprocessingOpOrPunc::Slash)
        h = Runtime::Divdc3;
    std::array<::codegen::gen::Field, 2> fields = {
        ::codegen::gen::Field{.offset = 0, .scalar = s},
        ::codegen::gen::Field{.offset = static_cast<uint64_t>(size),
                              .scalar = s}};
    Passing returned;
    uint64_t total = a.size_of_type(t);
    bool in_memory = false;
    if (r.windows) {
        /* Windows x64: 8 bytes in rax, 16 through a pointer the caller gives
           (the helper's own convention, libvccrt's) */
        in_memory = total == 16;
        if (in_memory)
            returned = {.kind = Passing::Kind::Result,
                        .size = total,
                        .align = static_cast<uint32_t>(a.alignment_of_type(t))};
        else
            returned = {.kind = Passing::Kind::Registers,
                        .pieces = 1,
                        .classes = {vir::VirClassInt},
                        .size = total,
                        .align = static_cast<uint32_t>(a.alignment_of_type(t))};
    } else if (!::codegen::gen::classify(
                   r.target, fields.data(), 2, total,
                   static_cast<uint32_t>(a.alignment_of_type(t)), true,
                   returned) ||
               returned.kind != Passing::Kind::Registers)
        return refuse("a complex result the target returns in memory");
    Signature signature;
    if (r.windows)
        signature.microsoft();
    signature.result(returned);
    for (size_t i = 0; i < 4; i++)
        signature.parameter(s);
    Value callee = b->symbol_address(::codegen::gen::runtime_reference(h));
    std::array<Value, 5> pieces;
    if (in_memory) {
        /* (the pointer first, SPEC-vir.md 9.2: the result is built in x) */
        std::array<Value, 5> words = {x.at, parts[0], parts[1], parts[2],
                                      parts[3]};
        b->call(callee, signature, words.data(), 5, &returned, pieces.data());
        return true;
    }
    b->call(callee, signature, parts.data(), 4, &returned, pieces.data());
    b->store_pieces(returned, x.at, x.align, pieces.data());
    return true;
}

Value Emitter::increment(const SemanticNode &n, Place &p)
{
    auto increment_node = n.as<SemanticNode::Kind::Increment>();
    if (record(node(increment_node.operand()).type).kind == Type::Kind::Atomic)
        return atomic_increment(n, p);
    if (!place(increment_node.operand(), p))
        return {};
    auto k = n.increment();
    Value old = b->load(p);
    if (p.scalar == Scalar::Bool) {
        /* [expr.pre.incr]/1 (C++14, removed in C++17): "If the operand is
           of type bool, it is set to true"; a decrement is ill-formed */
        if (k != IncrementKind::PreIncrement &&
            k != IncrementKind::PostIncrement)
            return refused("a decrement of a bool");
        Value truth = b->integer(old.type, 1);
        b->store(p, truth);
        if (k == IncrementKind::PostIncrement)
            return old;
        return truth;
    }
    bool down =
        k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement;
    if (p.scalar == Scalar::Ptr) {
        Value next = advance(old, node(increment_node.operand()).type,
                             b->integer(vir::Type::I32, 1), Scalar::I32, down);
        if (!next)
            return {};
        b->store(p, next);
        if (k == IncrementKind::PostIncrement ||
            k == IncrementKind::PostDecrement)
            return old;
        return next;
    }
    Value one;
    if (p.scalar == Scalar::F32 || p.scalar == Scalar::F64)
        one = b->floating(old.type, 1);
    else
        one = b->integer(old.type, 1);
    /* (a narrow type: the arithmetic in int, the result converted back) */
    Scalar computed = p.scalar;
    Value x = old;
    if (::codegen::gen::scalar_size(p.scalar) < 4) {
        computed = Scalar::I32;
        x = b->convert(old, p.scalar, computed);
        one = b->integer(vir::Type::I32, 1);
    }
    PreprocessingOpOrPunc op = PreprocessingOpOrPunc::Plus;
    if (k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement)
        op = PreprocessingOpOrPunc::Minus;
    Value next =
        b->convert(arithmetic(op, x, one, computed), computed, p.scalar);
    b->store(p, next);
    if (k == IncrementKind::PostIncrement || k == IncrementKind::PostDecrement)
        return old;
    /* (a bit-field holds the value truncated; a volatile one is read only
       where the program reads it) */
    if (p.width && !p.is_volatile)
        return b->load(p);
    return next;
}

bool Emitter::assignment(const SemanticNode &n, Place &p)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    QualifiedType target = node(assignment_node.left()).type, to;
    Type::Kind k = record(target).kind;
    const SemanticNode &left = node(assignment_node.left());
    /* a bit-field member's initialization is a store of its bits */
    bool bits = left.kind == SemanticNode::Kind::Member &&
                a.entity_table[left.declared_b()].bit_field;
    auto assigned = preprocessing_op_or_punc_primary(n.operator_token());
    if (volatile_wide(target) &&
        !(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned == PreprocessingOpOrPunc::Equal) {
        /* [expr.ass]/1: the right operand first, then each word stored once
           as volatile ([dcl.type.cv]/5) */
        Address made = temporary_object(unqualified(target));
        if (!initialize(made, unqualified(target), assignment_node.right()))
            return false;
        Address x;
        if (!address_of(assignment_node.left(), x))
            return false;
        volatile_copy(x, made, a.size_of_type(target));
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        return true;
    }
    if (volatile_wide(target) &&
        !(assignment_node.initializes() || assignment_node.member_store()))
        return refuse(
            "a compound assignment to a volatile vector or wide object");
    if (k == Type::Kind::Atomic &&
        !(assignment_node.initializes() || assignment_node.member_store()))
        return atomic_assignment(n, p);
    if (k == Type::Kind::Complex &&
        !(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned != PreprocessingOpOrPunc::Equal)
        return refuse("a compound assignment to a complex");
    if (!(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned != PreprocessingOpOrPunc::Equal &&
        (wide(target) || wide(assignment_node.computation()) ||
         wide(node(assignment_node.right()).type))) {
        if (bits)
            return refuse("a bit-field of an odd shape");
        return wide_compound(n, p);
    }
    if (is_vector_kind(k) &&
        !(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned != PreprocessingOpOrPunc::Equal) {
        /* [expr.ass]/6: E1 op= E2, the right operand first (/1) */
        PreprocessingOpOrPunc base = assigned;
        if (!vector(target) || !compound_operator(assigned, base))
            return refuse("a compound assignment to a vector");
        Address from, x;
        QualifiedType from_type;
        if (!vector_side(assignment_node.right(), target, from, from_type) ||
            !address_of(assignment_node.left(), x))
            return false;
        Address made = temporary_object(target);
        if (!vector_apply(made, target, base, x, target, from, from_type))
            return false;
        copy_object(x, made, target);
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        return true;
    }
    if (((assignment_node.initializes() || assignment_node.member_store()) &&
         !bits) ||
        referee_of(target, to) || in_memory(target) || k == Type::Kind::Array) {
        /* a member's initialization ([class.base.init]), or a class's
           trivial copy: the object at the left operand from the right */
        Address x;
        if (((assignment_node.initializes() ||
              assignment_node.member_store()) &&
             !bits) ||
            referee_of(target, to)) {
            if (!address_of(assignment_node.left(), x))
                return false;
            p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
            return initialize(x, target, assignment_node.right());
        }
        /* [abi:pod]: the object may be a base subobject whose tail
           padding holds a derived class's member: its data size only */
        SemanticIndex source = assignment_node.right();
        const SemanticNode &right = node(source);
        bool read = right.kind == SemanticNode::Kind::Conversion &&
                    right.conversion() == ConversionKind::LvalueToRvalue;
        if (read)
            source = right.as<SemanticNode::Kind::Conversion>().operand();
        /* [expr.ass]/1: the right operand first */
        Address from;
        if (node(source).category == ValueCategory::Prvalue) {
            /* [class.temporary]/2: the prvalue materialized, then copied
               (the list may read the object assigned) */
            if (!can_destroy_temporary(target))
                return refuse("a temporary with a destructor");
            from = temporary_object(target);
            if (!initialize(from, target, source))
                return false;
            temporary_made(target, from.at);
        } else if (!address_of(source, from)) {
            return false;
        } else if (read && k != Type::Kind::ClassType) {
            /* a built-in assignment's value, which the left operand may
               change; a class's copy reads through its reference later */
            Address held = temporary_object(target);
            copy_object(held, from, target);
            from = held;
        }
        if (!address_of(assignment_node.left(), x))
            return false;
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        copy_object(x, from, target);
        return true;
    }
    Scalar right = Scalar::I64;
    if (!scalar_of(node(assignment_node.right()).type, right))
        return refuse("an assignment of a value that is not a scalar");
    /* [expr.ass]/1: the right operand is sequenced before the left */
    Value v = value(assignment_node.right());
    if (!v)
        return false;
    if (!place(assignment_node.left(), p))
        return false;
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    if (op == PreprocessingOpOrPunc::Equal) {
        b->store(p, v);
        return true;
    }
    if (p.scalar == Scalar::Ptr) {
        if (op != PreprocessingOpOrPunc::PlusEqual &&
            op != PreprocessingOpOrPunc::MinusEqual)
            return refuse("a compound assignment to a pointer");
        Value next = advance(b->load(p), node(assignment_node.left()).type, v,
                             right, op == PreprocessingOpOrPunc::MinusEqual);
        if (!next)
            return false;
        b->store(p, next);
        return true;
    }
    Scalar computation = Scalar::I64;
    if (!scalar_of(assignment_node.computation(), computation))
        return refuse("a compound assignment's computation type");
    PreprocessingOpOrPunc arithmetic_op = PreprocessingOpOrPunc::Plus;
    if (!compound_operator(op, arithmetic_op))
        return refuse("a compound assignment");
    Value x = b->convert(b->load(p), p.scalar, computation);
    bool shift = arithmetic_op == PreprocessingOpOrPunc::LessLess ||
                 arithmetic_op == PreprocessingOpOrPunc::GreaterGreater;
    if (shift)
        v = b->convert(v, right, computation);
    else if (right != computation)
        return refuse("a compound assignment's operand of another type");
    Value result = arithmetic(arithmetic_op, x, v, computation);
    if (!result)
        return false;
    /* [conv.bool]: a bool is the result compared with zero */
    if (p.scalar == Scalar::Bool)
        result = truth(result, computation);
    else
        result = b->convert(result, computation, p.scalar);
    b->store(p, result);
    return true;
}

} // namespace cplusplus::codegen::virbuild
