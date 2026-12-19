/* conversions: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

Value Emitter::conversion(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    Scalar to = Scalar::I64, from = Scalar::I64;
    scalar_of(n.type, to);
    /* [ext:clang_vla] a cast to a variably modified type evaluates the
       bounds its type-id writes */
    if (a.has_variable_bound(n.type) &&
        !a.has_variable_bound(node(conversion_node.operand()).type) &&
        !evaluate_bounds(n.type))
        return {};
    switch (n.conversion()) {
    case ConversionKind::LvalueToRvalue: {
        /* [basic.def.odr]/4: a variable usable in constant expressions
           whose value is read is not odr-used: its value (a static data
           member initialized in its class has no definition to load) */
        /* ([expr.ref]/1: a static member named through an object is a
           comma, its left operand evaluated) */
        SemanticIndex read = conversion_node.operand();
        while (node(read).kind == SemanticNode::Kind::Comma) {
            if (!discard(node(read).as<SemanticNode::Kind::Comma>().left()))
                return {};
            read = node(read).as<SemanticNode::Kind::Comma>().right();
        }
        const SemanticNode &object = node(read);
        if (this_value && object.kind == SemanticNode::Kind::Entity &&
            object.declared_or_none_a() == this_entity)
            return this_value;
        if (object.kind == SemanticNode::Kind::Subscript &&
            bool_vector(
                node(object.as<SemanticNode::Kind::Subscript>().base()).type))
            return bool_lane(object, to);
        if (record(object.type).kind == Type::Kind::Atomic) {
            Scalar held = Scalar::I64;
            if (!scalar_of(record(object.type).operand, held) || held != to ||
                held == Scalar::Bool)
                return refused("a read of this atomic");
            /* (a constexpr one is folded by the C lowering: not here) */
            if (object.kind == SemanticNode::Kind::Entity &&
                a.entity_table[object.declared_a()].usable ==
                    Constness::Constant)
                return refused("a read of a constant atomic");
            Address x;
            if (!address_of(read, x))
                return {};
            Value loaded = b->atomic_load(atomic_place(x.at, held));
            /* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
            if (::codegen::gen::scalar_size(held) < 4)
                return b->convert(loaded, Scalar::I32, held);
            return atomic_value(loaded, held);
        }
        /* [dcl.init.list]/5: a std::initializer_list's pointer to its
           backing array */
        if (object.kind == SemanticNode::Kind::CompoundLiteral &&
            record(object.type).kind == Type::Kind::Array) {
            Address array;
            if (!address_of(read, array))
                return {};
            return array.at;
        }
        /* [expr.const]: a read that is a constant expression (a member of
           a constexpr object) is its value, which clang folds */
        /* (a reference's entity keeps no value of its referee, which may
           change: read through it) */
        QualifiedType referee;
        bool through_reference =
            object.kind == SemanticNode::Kind::Entity &&
            referee_of(a.entity_table[object.declared_a()].type, referee);
        if (n.evaluation == Constness::Constant && to != Scalar::Ptr &&
            !data_member_pointer(n.type) && !through_reference)
            return constant(to, conversion_node.offset());
        if (object.kind == SemanticNode::Kind::Entity) {
            const Entity &x = a.entity_table[object.declared_a()];
            if (x.kind == Entity::Kind::Variable && !through_reference &&
                !x.type.cv().has(cv_volatile)) {
                /* [expr.const]: a constexpr pointer's or pointer to
                   member's read is its initializer, as the C lowering's:
                   the variable is not odr-used */
                bool address = record(x.type).kind == Type::Kind::Pointer ||
                               data_member_pointer(x.type);
                /* (an internal const pointer's constant initializer too,
                   as clang folds it and drops the variable) */
                /* (a function's name converted: not the result of a call
                   that is converted, which runs once at initialization) */
                bool function_name = false;
                if (x.definition &&
                    node(x.definition).kind == SemanticNode::Kind::Conversion &&
                    node(x.definition).conversion() ==
                        ConversionKind::FunctionToPointer)
                    function_name =
                        node(node(x.definition)
                                 .as<SemanticNode::Kind::Conversion>()
                                 .operand())
                            .kind == SemanticNode::Kind::Entity;
                bool folded =
                    x.constexpr_ ||
                    (!x.automatic &&
                     x.linkage_of_name != Entity::Linkage::External &&
                     x.type.cv().has(cv_const) && x.definition &&
                     (node(x.definition).evaluation == Constness::Constant ||
                      function_name));
                if (address && folded && x.definition &&
                    node(x.definition).category == ValueCategory::Prvalue &&
                    record(node(x.definition).type).kind == record(x.type).kind)
                    return value(x.definition);
                if (x.usable == Constness::Constant) {
                    const Type &k = record(x.type);
                    if (k.kind == Type::Kind::Fundamental &&
                        k.fundamental == FundamentalType::StdNullptrT)
                        return b->integer(vir::Type::Ptr, 0);
                    if (to == Scalar::Ptr || data_member_pointer(x.type))
                        return refused("a read of a constant pointer variable");
                    return constant(to, x.value);
                }
                /* (the C walker folds an internal const arithmetic
                   variable from its constant initializer: a load would
                   keep the definition, which clang drops; a member or an
                   element is loaded by both) */
                if (!x.automatic &&
                    x.linkage_of_name != Entity::Linkage::External &&
                    x.type.cv().has(cv_const) && !address && x.definition) {
                    const SemanticNode &d = node(x.definition);
                    Scalar held = Scalar::I64;
                    if (d.category == ValueCategory::Prvalue &&
                        d.evaluation == Constness::Constant &&
                        scalar_of(d.type, held) && held == to)
                        return constant(to, d.value);
                }
            }
        }
        if (holds_bit_field(read))
            return conditional_read(read);
        Place p;
        if (!place(read, p))
            return {};
        return b->load(p);
    }
    case ConversionKind::VectorCast:
    case ConversionKind::BitCast: {
        /* [bit.cast], [ext:gnu_vector_size]: the source's bytes read as
           the destination */
        Address source;
        if (!object_bytes(conversion_node.operand(), source))
            return {};
        return b->load(
            {.address = source.at, .scalar = to, .align = source.align});
    }
    case ConversionKind::DerivedToBase:
    case ConversionKind::BaseToDerived: {
        /* [conv.ptr]/3, [expr.static.cast]/11: a non-virtual base's
           offset added or subtracted; a null pointer stays one */
        const Entity &base = a.entity_table[n.declared_b()];
        if (base.virtual_base &&
            n.conversion() == ConversionKind::DerivedToBase)
            return virtual_base_pointer(n);
        if (base.virtual_base)
            return refused("a conversion to or from a virtual base");
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        auto offset = static_cast<int64_t>(base.details().offset);
        if (!offset)
            return v;
        if (n.conversion() == ConversionKind::BaseToDerived)
            offset = -offset;
        /* (the offset times whether the pointer is not null: no branch) */
        Value nonnull = b->convert(
            b->compare(Compare::Ne, v, b->integer(vir::Type::Ptr, 0), false),
            Scalar::U32, Scalar::I64);
        return b->offset(v, b->binary(::codegen::gen::Binary::Mul, nonnull,
                                      b->integer(vir::Type::I64, offset), false,
                                      false));
    }
    case ConversionKind::PointerToIntegral:
    case ConversionKind::IntegralToPointer:
    case ConversionKind::Integral:
    case ConversionKind::Floating:
    case ConversionKind::FloatingIntegral: {
        if (Wide w = wide_kind(node(conversion_node.operand()).type);
            w != Wide::None) {
            Address source;
            if (!wide_operand(conversion_node.operand(), source))
                return {};
            return wide_to_scalar(source, w, to);
        }
        if (!scalar_of(node(conversion_node.operand()).type, from))
            return refused("a conversion from a type that is not a scalar");
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        if (to == Scalar::Bool)
            return truth(v, from);
        return b->convert(v, from, to);
    }
    case ConversionKind::Boolean: {
        if (member_function_pointer(node(conversion_node.operand()).type))
            return member_function_test(conversion_node.operand());
        if (Wide w = wide_kind(node(conversion_node.operand()).type);
            w != Wide::None) {
            Address source;
            if (!wide_operand(conversion_node.operand(), source))
                return {};
            return wide_truth(source, w);
        }
        if (!scalar_of(node(conversion_node.operand()).type, from))
            return refused("a conversion from a type that is not a scalar");
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        if (data_member_pointer(node(conversion_node.operand()).type))
            return b->compare(Compare::Ne, v,
                              b->integer(::codegen::gen::scalar_type(from), -1),
                              false);
        return truth(v, from);
    }
    case ConversionKind::DynamicCast:
        return dynamic_cast_pointer(n);
    case ConversionKind::DynamicCastReference:
        return dynamic_cast_reference(n);
    case ConversionKind::NullMemberPointer: {
        Scalar null_width = Scalar::I64;
        if (!data_member_pointer(n.type) || !scalar_of(n.type, null_width))
            return refused("a conversion");
        if (!discard(conversion_node.operand()))
            return {};
        return b->integer(::codegen::gen::scalar_type(null_width), -1);
    }
    case ConversionKind::MemberPointerQualification:
        return value(conversion_node.operand());
    case ConversionKind::MemberPointerToDerived:
    case ConversionKind::MemberPointerToBase: {
        /* [abi:data-member-pointers] the base's offset added or
           subtracted, a null pointer kept */
        Scalar width = Scalar::I64;
        if (!data_member_pointer(n.type) || !scalar_of(n.type, width))
            return refused("a conversion");
        auto by = static_cast<int64_t>(conversion_node.offset());
        if (n.conversion() == ConversionKind::MemberPointerToBase)
            by = -by;
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        vir::Type word = ::codegen::gen::scalar_type(width);
        Value held =
            b->convert(b->compare(Compare::Ne, v, b->integer(word, -1), false),
                       Scalar::Bool, width);
        Value moved = b->binary(::codegen::gen::Binary::Mul, held,
                                b->integer(word, by), false, false);
        return b->binary(::codegen::gen::Binary::Add, v, moved, false, false);
    }
    case ConversionKind::NullPointer:
        if (!discard(conversion_node.operand()))
            return {};
        return b->integer(vir::Type::Ptr, 0);
    case ConversionKind::ArrayToPointer:
    case ConversionKind::FunctionToPointer: {
        /* [conv.array], [conv.func]: the first element's address, the
           function's */
        Address x;
        if (!address_of(conversion_node.operand(), x))
            return {};
        return x.at;
    }
    case ConversionKind::Pointer:
    case ConversionKind::QualificationCast:
    case ConversionKind::PointerCast:
        return value(conversion_node.operand());
    default:
        return refused("a conversion");
    }
}

/* [expr.dynamic.cast]/7, /8: a null pointer stays one; to void * the most
   derived object, the offset to top ([abi:vtable-components]) from this
   one, else __dynamic_cast ([abi:dynamic_cast]) */
Value Emitter::dynamic_cast_pointer(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    const Type &to = record(record(n.type).operand);
    bool to_void = to.kind == Type::Kind::Fundamental &&
                   to.fundamental == FundamentalType::Void;
    uint32_t source_info = 0, target_info = 0, function = 0, bad_cast = 0;
    if (!to_void &&
        !r.unit.dynamic_cast_symbols(
            record(node(conversion_node.operand()).type).operand.unqualified(),
            record(n.type).operand.unqualified(), &source_info, &target_info,
            &function, &bad_cast))
        return refused("a dynamic_cast without type information");
    Value v = value(conversion_node.operand());
    if (!v)
        return {};
    Place result = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(result, b->integer(vir::Type::Ptr, 0));
    Label there = b->label(), done = b->label();
    b->branch_if(truth(v, Scalar::Ptr), there, done);
    b->place(there);
    if (to_void) {
        Value table =
            b->load({.address = v, .scalar = Scalar::Ptr, .align = 8});
        Value top = b->load({.address = b->offset(table, int64_t{-16}),
                             .scalar = Scalar::I64,
                             .align = 8});
        b->store(result, b->offset(v, top));
    } else {
        Signature signature;
        signature.result(Scalar::Ptr);
        for (int i = 0; i < 3; i++)
            signature.parameter(Scalar::Ptr);
        signature.parameter(Scalar::I64);
        std::array<Value, 4> arguments = {v, b->symbol_address(source_info),
                                          b->symbol_address(target_info),
                                          b->integer(vir::Type::I64, -1)};
        b->store(result, b->call(b->symbol_address(function), signature,
                                 arguments.data(), 4, Scalar::Ptr, true));
    }
    b->branch(done);
    b->place(done);
    return b->load(result);
}

/* [expr.dynamic.cast]/9: on the object's address, never null; where
   __dynamic_cast finds no object, __cxa_bad_cast throws ([abi:dynamic_cast]) */
Value Emitter::dynamic_cast_reference(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    uint32_t source_info = 0, target_info = 0, function = 0, bad_cast = 0;
    if (!r.unit.dynamic_cast_symbols(
            record(node(conversion_node.operand()).type).operand.unqualified(),
            record(n.type).operand.unqualified(), &source_info, &target_info,
            &function, &bad_cast))
        return refused("a dynamic_cast without type information");
    Value v = value(conversion_node.operand());
    if (!v)
        return {};
    Signature signature;
    signature.result(Scalar::Ptr);
    for (int i = 0; i < 3; i++)
        signature.parameter(Scalar::Ptr);
    signature.parameter(Scalar::I64);
    std::array<Value, 4> arguments = {v, b->symbol_address(source_info),
                                      b->symbol_address(target_info),
                                      b->integer(vir::Type::I64, -1)};
    Value found = b->call(b->symbol_address(function), signature,
                          arguments.data(), 4, Scalar::Ptr, true);
    Place held = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(held, found);
    Label missing = b->label(), done = b->label();
    b->branch_if(truth(found, Scalar::Ptr), done, missing);
    b->place(missing);
    Label pad;
    if (r.exceptions && !unwind_pad(pad))
        return refused("a call that may throw where an exception needs a "
                       "landing pad");
    Signature none;
    b->unwind_to(pad);
    b->call(b->symbol_address(bad_cast), none, Scalar::Ptr, false);
    b->unwind_to({});
    b->trap();
    b->place(done);
    return b->load(held);
}

/* [class.mi]/4: a virtual base is where the object's virtual table says
   ([abi:vtable-components] vbase offset); a null pointer stays one */
Value Emitter::virtual_base_pointer(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    const Entity &base = a.entity_table[n.declared_b()];
    EntityIndex v = record(base.type).entity;
    Value object = value(conversion_node.operand());
    if (!object)
        return {};
    /* [class.cdtor]: in a complete object variant *this is a complete
       object, whose layout gives the offset */
    if ((r.variant == 1 || r.variant == 3) &&
        base.enclosing == a.entity_table[r.function].enclosing &&
        at_this(conversion_node.operand()))
        return b->offset(object, static_cast<int64_t>(base.details().offset));
    Place held = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(held, object);
    Label adjust = b->label(), done = b->label();
    b->branch_if(truth(object, Scalar::Ptr), adjust, done);
    b->place(adjust);
    Value moved =
        vbase_adjusted(object, base.enclosing.to_class(), a.class_of(v));
    if (!moved)
        return {};
    b->store(held, moved);
    b->branch(done);
    b->place(done);
    return b->load(held);
}

Value Emitter::vbase_adjusted(Value object, sema::Class k, sema::Class v)
{
    uint32_t index = VtableLayout{a}.vbase_offset_index(k, v);
    if (!index)
        return refused("a virtual base without a vbase offset");
    Value table =
        b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    int64_t slot = -int64_t{index};
    Value offset = b->load({.address = b->offset(table, slot * 8),
                            .scalar = Scalar::I64,
                            .align = 8});
    return b->offset(object, offset);
}

Value Emitter::arithmetic(PreprocessingOpOrPunc op, Value x, Value y, Scalar s)
{
    bool is_signed = ::codegen::gen::scalar_is_signed(s);
    /* [expr.pre]/4: signed overflow is undefined (-fwrapv: it wraps) */
    bool nsw = is_signed && !r.wrapv;
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        return b->binary(::codegen::gen::Binary::Add, x, y, is_signed, nsw);
    case PreprocessingOpOrPunc::Minus:
        return b->binary(::codegen::gen::Binary::Sub, x, y, is_signed, nsw);
    case PreprocessingOpOrPunc::Star:
        return b->binary(::codegen::gen::Binary::Mul, x, y, is_signed, nsw);
    case PreprocessingOpOrPunc::Slash:
        return b->binary(::codegen::gen::Binary::Div, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Percent:
        return b->binary(::codegen::gen::Binary::Rem, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Ampersand:
        return b->binary(::codegen::gen::Binary::And, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Bar:
        return b->binary(::codegen::gen::Binary::Or, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Caret:
        return b->binary(::codegen::gen::Binary::Xor, x, y, is_signed, false);
    case PreprocessingOpOrPunc::LessLess:
        return b->binary(::codegen::gen::Binary::Shl, x, y, is_signed, false);
    case PreprocessingOpOrPunc::GreaterGreater:
        return b->binary(::codegen::gen::Binary::Shr, x, y, is_signed, false);
    default:
        return refused("a binary operator");
    }
}

Value Emitter::binary(const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    Scalar left = Scalar::I64, right = Scalar::I64;
    if (member_function_pointer(node(binary_node.left()).type))
        return member_function_equality(n);
    Wide wl = wide_kind(node(binary_node.left()).type),
         wr = wide_kind(node(binary_node.right()).type);
    if (wl != Wide::None || wr != Wide::None) {
        auto op = preprocessing_op_or_punc_primary(n.operator_token());
        bool shift = op == PreprocessingOpOrPunc::LessLess ||
                     op == PreprocessingOpOrPunc::GreaterGreater;
        if (shift && wl == Wide::None &&
            scalar_of(node(binary_node.left()).type, left)) {
            Value x = value(binary_node.left());
            if (!x)
                return {};
            Value count = shift_count(binary_node.right());
            if (!count)
                return {};
            return arithmetic(op, x, b->convert(count, Scalar::I32, left),
                              left);
        }
        Compare c = Compare::Eq;
        if (wl != wr || !comparison_of(op, c))
            return refused("an operator on a wide fundamental type");
        Address x, y;
        if (!wide_operand(binary_node.left(), x) ||
            !wide_operand(binary_node.right(), y))
            return {};
        return wide_compare(c, wl, x, y);
    }
    if (!scalar_of(node(binary_node.left()).type, left) ||
        !scalar_of(node(binary_node.right()).type, right))
        return refused("an operand that is not a scalar");
    if (left == Scalar::Ptr || right == Scalar::Ptr) {
        auto op = preprocessing_op_or_punc_primary(n.operator_token());
        if (op == PreprocessingOpOrPunc::Plus ||
            op == PreprocessingOpOrPunc::Minus)
            return pointer_arithmetic(n, left, right);
    }
    Value x = value(binary_node.left());
    if (!x)
        return {};
    /* (the left operand's value across an await in the right) */
    bool awaits = contains_await(binary_node.right());
    Address held;
    if (awaits)
        held = await_spill(x, left);
    Value y = value(binary_node.right());
    if (!y)
        return {};
    if (awaits)
        x = await_reload(held, left);
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    /* (pointers compare as addresses, unsigned) */
    bool is_signed = ::codegen::gen::scalar_is_signed(left);
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        return b->compare(Compare::Eq, x, y, is_signed);
    case PreprocessingOpOrPunc::ExclamationEqual:
        return b->compare(Compare::Ne, x, y, is_signed);
    case PreprocessingOpOrPunc::Less:
        return b->compare(Compare::Lt, x, y, is_signed);
    case PreprocessingOpOrPunc::LessEqual:
        return b->compare(Compare::Le, x, y, is_signed);
    case PreprocessingOpOrPunc::Greater:
        return b->compare(Compare::Gt, x, y, is_signed);
    case PreprocessingOpOrPunc::GreaterEqual:
        return b->compare(Compare::Ge, x, y, is_signed);
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
        /* [expr.shift]/1: the operands are promoted apart; the count in the
           left operand's type */
        y = b->convert(y, right, left);
        break;
    default:
        if (left != right)
            return refused("operands of different types");
        break;
    }
    return arithmetic(op, x, y, left);
}

/* [expr.add]/4, /5: a pointer plus or minus an integer, the difference of
   two pointers in elements */
Value Emitter::pointer_arithmetic(const SemanticNode &n, Scalar left,
                                  Scalar right)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    bool subtract = preprocessing_op_or_punc_primary(n.operator_token()) ==
                    PreprocessingOpOrPunc::Minus;
    Value x = value(binary_node.left());
    if (!x)
        return {};
    Value y = value(binary_node.right());
    if (!y)
        return {};
    if (left == Scalar::Ptr && right == Scalar::Ptr) {
        const Type &k = record(node(binary_node.left()).type);
        uint64_t size = a.size_of_type(k.operand);
        if (k.kind != Type::Kind::Pointer || !size)
            return refused("a difference of pointers to incomplete types");
        Value bytes = b->difference(x, y);
        Scalar result = Scalar::I64;
        if (!scalar_of(n.type, result))
            return refused("a difference's type");
        /* (the bytes are a multiple of the size, [expr.add]/5: a power of two is an
           arithmetic shift, as clang's exact division, std::vector's size()) */
        if (size != 1 && std::has_single_bit(size))
            bytes =
                b->binary(Binary::Shr, bytes,
                          b->integer(vir::Type::I64, std::countr_zero(size)),
                          true, false);
        else if (size != 1)
            bytes = b->binary(
                Binary::Div, bytes,
                b->integer(vir::Type::I64, static_cast<int64_t>(size)), true,
                false);
        return b->convert(bytes, Scalar::I64, result);
    }
    if (left == Scalar::Ptr)
        return advance(x, node(binary_node.left()).type, y, right, subtract);
    return advance(y, node(binary_node.right()).type, x, left, false);
}

/* a glvalue conditional one of whose operands is a bit-field ([expr.cond]/4:
   `x ? p->a : p->b`, an lvalue of the field's type) */
bool Emitter::holds_bit_field(SemanticIndex index) const
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Member)
        return a.entity_table[n.declared_b()].bit_field;
    if (n.kind != SemanticNode::Kind::Conditional ||
        n.category == ValueCategory::Prvalue)
        return false;
    auto chosen = n.as<SemanticNode::Kind::Conditional>();
    return chosen.when_true() && (holds_bit_field(chosen.when_true()) ||
                                  holds_bit_field(chosen.when_false()));
}

/* the value a glvalue holds, a conditional's read on the path of each
   operand: a bit-field has no address for the conditional to choose */
Value Emitter::conditional_read(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    if (n.kind != SemanticNode::Kind::Conditional ||
        n.category == ValueCategory::Prvalue ||
        !n.as<SemanticNode::Kind::Conditional>().when_true()) {
        Place p;
        if (!place(index, p))
            return {};
        return b->load(p);
    }
    Counted conditionally(branches);
    /* read before condition(): folding can add semantic nodes and move n */
    auto chosen = n.as<SemanticNode::Kind::Conditional>();
    const SemanticIndex test = chosen.condition(), first = chosen.when_true(),
                        second = chosen.when_false();
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refused("a conditional bit-field read that is not a scalar");
    Label done;
    Place slot;
    temporary(s, done, slot);
    Label then = b->label(), otherwise = b->label();
    if (!condition(test, then, otherwise))
        return {};
    b->place(then);
    Value x = conditional_read(first);
    if (!x)
        return {};
    b->store(slot, x);
    b->branch(done);
    b->place(otherwise);
    Value y = conditional_read(second);
    if (!y)
        return {};
    b->store(slot, y);
    b->place(done);
    return b->load(slot);
}

/* a slot for a value chosen by control flow, and the label after it */
Value Emitter::temporary(Scalar s, Label &done, Place &slot)
{
    uint32_t size = ::codegen::gen::scalar_size(s);
    slot = {.address = b->slot(size, size), .scalar = s, .align = size};
    done = b->label();
    return slot.address;
}

Value Emitter::logical(const SemanticNode &n)
{
    Counted conditionally(branches);
    /* read before condition(): folding can add semantic nodes and move n */
    const SemanticIndex lhs = n.children()[0], rhs = n.children()[1];
    /* [expr.log.and], [expr.log.or]: the second operand only when the first
       does not decide */
    bool is_and = n.kind == SemanticNode::Kind::LogicalAnd;
    Label done;
    Place slot;
    temporary(Scalar::Bool, done, slot);
    Label second = b->label(), decided = b->label();
    /* (&& decides when false, || when true) */
    bool first = false;
    if (is_and)
        first = condition(lhs, second, decided);
    else
        first = condition(lhs, decided, second);
    if (!first)
        return {};
    b->place(decided);
    b->store(slot, b->integer(vir::Type::I32, static_cast<int64_t>(!is_and)));
    b->branch(done);
    b->place(second);
    Scalar s = Scalar::I64;
    if (!scalar_of(node(rhs).type, s))
        return refused("an operand that is not a scalar");
    Value v = value(rhs);
    if (!v)
        return {};
    b->store(slot, truth(v, s));
    b->place(done);
    return b->load(slot);
}

Value Emitter::conditional(const SemanticNode &n)
{
    auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
    Counted conditionally(branches);
    /* a constant condition: only the operand it chooses is built, as
       clang's ConstantFoldsToSimpleInteger, at -O0 too (the other may
       name what is never defined: the kernel's _IOC_TYPECHECK) */
    uint64_t chosen = 0;
    if (conditional_node.when_true() &&
        node(conditional_node.condition()).evaluation == Constness::Constant &&
        r.unit.integer_value(conditional_node.condition(), &chosen)) {
        if (chosen)
            return value(conditional_node.when_true());
        return value(conditional_node.when_false());
    }
    Scalar s = Scalar::I64;
    scalar_of(n.type, s);
    Label done;
    Place slot;
    temporary(s, done, slot);
    if (!conditional_node.when_true()) {
        /* [ext:gnu_conditional_omitted] the first operand, converted (d)
           and evaluated once, is the result when it is nonzero */
        Value first = value(conditional_node.omitted_operand());
        if (!first)
            return {};
        b->store(slot, first);
        Label otherwise = b->label();
        b->branch_if(truth(first, s), done, otherwise);
        b->place(otherwise);
        Value second = value(conditional_node.when_false());
        if (!second)
            return {};
        b->store(slot, second);
        b->place(done);
        return b->load(slot);
    }
    Label then = b->label(), otherwise = b->label();
    if (!condition(conditional_node.condition(), then, otherwise))
        return {};
    b->place(then);
    Value x = value(conditional_node.when_true());
    if (!x)
        return {};
    b->store(slot, x);
    b->branch(done);
    b->place(otherwise);
    Value y = value(conditional_node.when_false());
    if (!y)
        return {};
    b->store(slot, y);
    b->place(done);
    return b->load(slot);
}

/* [class.virtual]/16: the final overrider, whose address the object's
   virtual table holds at the function's slot ([abi:vtable-components]);
   read before the arguments ([expr.call]/8) */
Value Emitter::virtual_call(const SemanticNode &n,
                            Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    if (node(call_node.callee()).kind != SemanticNode::Kind::Entity ||
        !call_node.object())
        return refused("a virtual call of what is not a named function");
    const Entity &f = a.entity_table[node(call_node.callee()).declared_a()];
    auto slot = static_cast<int64_t>(f.details().vtable_slot);
    Value object, callee;
    /* [expr.ass]/1: an assignment's right operand before its object */
    if (call_node.right_first()) {
        late_object = call_node.object();
        late_slot = slot;
    } else {
        object = value(call_node.object());
        if (!object)
            return {};
        callee = virtual_callee(object, slot);
    }
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    pending_tail = tail_node == n;
    psabi_calls({}, n.at, f.type, items);
    return call_symbol(callee, f.type, function_cannot_throw(f), object, items,
                       into);
}

Value Emitter::virtual_callee(Value object, int64_t slot)
{
    Value table =
        b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    return b->load({.address = b->offset(table, slot * 8),
                    .scalar = Scalar::Ptr,
                    .align = 8});
}

} // namespace cplusplus::codegen::virbuild
