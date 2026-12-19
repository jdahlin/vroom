/* initialize: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

bool Emitter::initialize(const Address &x, QualifiedType t, SemanticIndex init)
{
    /* a placement argument kept for the pad: copied from where it was made */
    if (Optional<const Saved &> kept = saved_node(init);
        kept && kept->address.at && record(t).kind == Type::Kind::ClassType &&
        node(init).category == ValueCategory::Prvalue) {
        copy_object(x, kept->address, t);
        return true;
    }
    const SemanticNode &n = node(init);
    /* [expr.await]/3.5: the handle to the coroutine, whose one pointer is the
       frame's address; the awaited value is await_resume's */
    if (n.kind == SemanticNode::Kind::CoroutineHandle && in_coroutine) {
        b->store({.address = x.at, .scalar = Scalar::Ptr, .align = x.align},
                 coroutine_frame);
        return true;
    }
    if (n.kind == SemanticNode::Kind::Await)
        return await_begin(n) &&
               initialize(x, t, n.as<SemanticNode::Kind::Await>().resume());
    Scalar s = Scalar::I64;
    QualifiedType to;
    if (referee_of(t, to)) {
        Value v = reference(init);
        if (!v)
            return false;
        b->store({.address = x.at, .scalar = Scalar::Ptr, .align = x.align}, v);
        return true;
    }
    if (scalar_of(t, s)) {
        Value v = value(init);
        if (!v)
            return false;
        b->store({.address = x.at,
                  .scalar = s,
                  .align = x.align,
                  .is_volatile = t.cv().has(cv_volatile)},
                 v);
        return true;
    }
    /* [ext:clang_atomic] initialized as the value type, not atomically */
    if (atomic_of(t, s))
        return initialize(x, record(t).operand, init);
    if (volatile_wide(t)) {
        Address made = temporary_object(unqualified(t));
        if (!initialize(made, unqualified(t), init))
            return false;
        volatile_copy(x, made, a.size_of_type(t));
        return true;
    }
    if (complex(t)) {
        bool handled = false;
        bool ok = complex_initialize(x, t, init, handled);
        if (handled)
            return ok;
    }
    if (member_function_pointer(t)) {
        /* (the initializer's own type may be a base's pointer: the size of
           what is stored is the destination's) */
        uint64_t outer_size = member_function_size;
        member_function_size = a.size_of_type(t);
        bool ok = initialize_member_function(x, init);
        member_function_size = outer_size;
        return ok;
    }
    if (wide(t)) {
        bool handled = false;
        bool ok = wide_initialize(x, t, init, handled);
        if (handled)
            return ok;
    }
    switch (n.kind) {
    case SemanticNode::Kind::Binary:
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr: {
        auto op = preprocessing_op_or_punc_primary(n.operator_token());
        if (n.kind == SemanticNode::Kind::LogicalAnd)
            op = PreprocessingOpOrPunc::AmpersandAmpersand;
        if (n.kind == SemanticNode::Kind::LogicalOr)
            op = PreprocessingOpOrPunc::BarBar;
        if (op == PreprocessingOpOrPunc::Spaceship &&
            record(t).kind == Type::Kind::ClassType)
            return three_way(x, t, n);
        return vector_binary(x, t, op, n.children()[0], n.children()[1]);
    }
    case SemanticNode::Kind::Unary:
        return vector_unary(
            x, t, preprocessing_op_or_punc_primary(n.operator_token()),
            n.as<SemanticNode::Kind::Unary>().operand());
    case SemanticNode::Kind::VectorShuffle:
        return vector_builtin(x, t, n);
    case SemanticNode::Kind::Zero: {
        /* [dcl.init]/6: zero-initialization (a null pointer to data
           member is not all zero bytes; an empty class has no bytes of
           its own) */
        if (a.holds_data_member_pointer(t)) {
            /* the bytes zero, then each pointer to a data member -1 */
            OwnedArray<NullMemberPointer> nulls;
            if (!null_member_pointers(t, 0, nulls))
                return refuse("a zero-initialized pointer to data member");
            b->fill(x.at, x.align, 0, copy_size(t));
            for (const NullMemberPointer &null : nulls) {
                vir::Type width = vir::Type::I64;
                Scalar scalar = Scalar::I64;
                if (null.size == 4) {
                    width = vir::Type::I32;
                    scalar = Scalar::I32;
                }
                b->store({.address = b->offset(x.at, word(null.offset)),
                          .scalar = scalar,
                          .align = align_at(x.align, null.offset)},
                         b->integer(width, -1));
            }
            return true;
        }
        b->fill(x.at, x.align, 0, copy_size(t));
        return true;
    }
    case SemanticNode::Kind::Construct: {
        auto construct_node = n.as<SemanticNode::Kind::Construct>();
        if (construct_node.object())
            return refuse("a construction of another object");
        if (record(t).kind != Type::Kind::Array)
            return construct(n, x.at);
        /* [dcl.init]/7.2: each element, first to last */
        QualifiedType element = t;
        while (record(element).kind == Type::Kind::Array)
            element = record(element).operand;
        uint64_t step = a.size_of_type(element);
        if (!step)
            return refuse("an array of an element of no size");
        uint64_t count = a.size_of_type(t) / step;
        Value index = b->slot(8, 8);
        Place at = {.address = index, .scalar = Scalar::I64, .align = 8};
        b->store(at, b->integer(vir::Type::I64, 0));
        Label head = b->label(), body = b->label(), done = b->label();
        b->place(head);
        Value i = b->load(at);
        b->branch_if(
            b->compare(::codegen::gen::Compare::Lt, i,
                       b->integer(vir::Type::I64, static_cast<int64_t>(count)),
                       false),
            body, done);
        b->place(body);
        Value offset =
            b->binary(::codegen::gen::Binary::Mul, i,
                      b->integer(vir::Type::I64, static_cast<int64_t>(step)),
                      false, false);
        auto mark = cleanups.size();
        Cleanup c;
        if (cleanup_of(element, x.at, c)) {
            c.step = step;
            c.built = index;
            c.eh_only = true;
            cleanups.append(c);
        }
        {
            /* [class.temporary]/5: a default argument's temporaries are
               destroyed before the next element */
            FullExpression one(*this);
            if (!construct(n, b->offset(x.at, offset)) || !one.end())
                return false;
        }
        forget(mark, [](const Cleanup &made) { return made.eh_only; });
        b->store(at, b->binary(::codegen::gen::Binary::Add, i,
                               b->integer(vir::Type::I64, 1), false, false));
        b->branch(head);
        b->place(done);
        return true;
    }
    case SemanticNode::Kind::Conversion: {
        auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
        if (n.conversion() == ConversionKind::BitCast) {
            Address source;
            if (!object_bytes(conversion_node.operand(), source))
                return false;
            copy_object(x, source, t);
            return true;
        }
        if (n.conversion() == ConversionKind::VectorCast) {
            Address source;
            if (!object_bytes(conversion_node.operand(), source))
                return false;
            copy_object(x, source, t);
            return true;
        }
        if (n.conversion() == ConversionKind::VectorSplat) {
            /* [ext:clang_ext_vector_type] the scalar once, in every lane */
            Scalar element = Scalar::I64;
            if (!vector(t) || !scalar_of(record(t).operand, element))
                return refuse("a conversion");
            Value v = value(conversion_node.operand());
            if (!v)
                return false;
            uint64_t step = ::codegen::gen::scalar_size(element);
            for (uint64_t at = 0; at < a.size_of_type(t); at += step)
                b->store({.address = b->offset(x.at, static_cast<int64_t>(at)),
                          .scalar = element,
                          .align = align_at(x.align, at)},
                         v);
            return true;
        }
        if (n.conversion() == ConversionKind::ArrayToPointer &&
            record(t).kind == Type::Kind::Array) {
            /* [class.copy.assign]/13.2: an array of bytewise-assigned
               elements, from the source array */
            if (node(conversion_node.operand()).type.cv().has(cv_volatile) ||
                t.cv().has(cv_volatile))
                return refuse("a volatile array copy");
            Address source;
            if (!address_of(conversion_node.operand(), source))
                return false;
            if (a.size_of_type(t))
                copy_object(x, source, t);
            return true;
        }
        if (n.conversion() == ConversionKind::VectorConvert)
            return vector_convert(x, t, n);
        /* a trivially copyable class copied as its bytes */
        if (n.conversion() != ConversionKind::LvalueToRvalue)
            return refuse("a conversion");
        bool is_volatile =
            node(conversion_node.operand()).type.cv().has(cv_volatile);
        if (SemanticIndex made = folded_wide(conversion_node.operand()))
            return initialize(x, t, made);
        Address from;
        if (!address_of(conversion_node.operand(), from))
            return false;
        if (is_volatile &&
            (wide(unqualified(t)) || is_vector_kind(record(t).kind))) {
            volatile_copy(x, from, a.size_of_type(t));
            return true;
        }
        copy_object(x, from, t);
        return true;
    }
    case SemanticNode::Kind::VaArg: {
        Address from;
        if (!va_argument(n, from))
            return false;
        if (copy_size(t))
            copy_object(x, from, t);
        return true;
    }
    case SemanticNode::Kind::InitializerList: {
        /* [except.ctor]/3: the subobjects built are destroyed if a later
           initializer throws */
        auto mark = cleanups.size();
        uint32_t depth = ++lists;
        bool ok = initialize_list(x, t, n);
        lists--;
        forget(mark, [&](const Cleanup &c) { return c.list == depth; });
        return ok;
    }
    case SemanticNode::Kind::Call:
        return call(n, x).id != 0;
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer: {
        CallSite site(*this, n);
        size_t mark = locals.size();
        bool ok = (n.kind == SemanticNode::Kind::DefaultArgument ||
                   bind_aggregate_this(n)) &&
                  initialize(x, t, n.children()[0]);
        locals.resize(mark);
        return ok;
    }
    case SemanticNode::Kind::Comma:
        return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
               initialize(x, t, n.as<SemanticNode::Kind::Comma>().right());
    case SemanticNode::Kind::StatementExpression:
        return statement_expression(n, [&] {
            /* (analysis leaves a class result an lvalue: its bytes, where
               a copy is those) */
            const Type &k = record(t);
            QualifiedType element;
            if (node(n.as<SemanticNode::Kind::StatementExpression>().result())
                        .category == ValueCategory::Prvalue ||
                k.kind != Type::Kind::ClassType ||
                !a.trivial_member(
                    a.class_of(k.entity),
                    SemanticAnalysis::ImplicitMember::CopyConstructor) ||
                a.emitted_destructor(t, element))
                return initialize(
                    x, t,
                    n.as<SemanticNode::Kind::StatementExpression>().result());
            Address from;
            if (!address_of(
                    n.as<SemanticNode::Kind::StatementExpression>().result(),
                    from))
                return false;
            copy_object(x, from, t);
            return true;
        });
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
        Counted conditionally(branches);
        if (!conditional_node.when_true())
            return refuse("a conditional without a second operand");
        Label then = b->label(), otherwise = b->label(), done = b->label();
        if (!condition(conditional_node.condition(), then, otherwise))
            return false;
        b->place(then);
        if (!initialize(x, t, conditional_node.when_true()))
            return false;
        b->branch(done);
        b->place(otherwise);
        if (!initialize(x, t, conditional_node.when_false()))
            return false;
        b->place(done);
        return true;
    }
    case SemanticNode::Kind::StringLiteral:
    case SemanticNode::Kind::PredefinedName: {
        /* [dcl.init.string]/3: the literal's units, the rest zero */
        Address from;
        if (!address_of(init, from))
            return false;
        uint64_t size = a.size_of_type(t);
        uint64_t length = a.size_of_type(n.type);
        common::keep_min(length, size);
        b->copy(x.at, x.align, from.at, from.align, length);
        if (length < size)
            b->fill(b->offset(x.at, static_cast<int64_t>(length)), 1, 0,
                    size - length);
        return true;
    }
    default:
        return refuse("an object initialized from what is not built yet");
    }
}

/* [ext:clang_convertvector] each lane converted */
bool Emitter::vector_convert(const Address &x, QualifiedType t,
                             const SemanticNode &n)
{
    const SemanticIndex operand =
        n.as<SemanticNode::Kind::Conversion>().operand();
    QualifiedType source_type = node(operand).type;
    Scalar to = Scalar::I64, from = Scalar::I64;
    if (bool_vector(t) && vector(source_type) &&
        scalar_of(record(source_type).operand, from)) {
        /* [ext:clang_ext_vector_type] a bit per lane, set where nonzero */
        Address source;
        if (!materialize(operand, source))
            return false;
        Value bits = b->integer(vir::Type::I64, 0);
        for (uint64_t i = 0; i < record(t).bound; i++) {
            Value lane = load_lane(source, from, i);
            Value zero;
            if (::codegen::gen::scalar_is_float(from))
                zero = b->floating(lane.type, 0);
            else
                zero = b->integer(lane.type, 0);
            Value set = b->compare(Compare::Ne, lane, zero, false);
            Value wide_bit = b->convert(set, Scalar::I32, Scalar::U64);
            bits = b->binary(
                Binary::Or, bits,
                b->binary(Binary::Shl, wide_bit,
                          b->integer(vir::Type::I64, static_cast<int64_t>(i)),
                          false, false),
                false, false);
        }
        auto size = static_cast<uint32_t>(a.size_of_type(t));
        for (uint32_t i = 0; i < size; i++) {
            Value byte = b->binary(
                Binary::Shr, bits,
                b->integer(vir::Type::I64, static_cast<int64_t>(i * 8)), false,
                false);
            Value stored_at = b->offset(x.at, static_cast<int64_t>(i));
            Value stored = b->convert(byte, Scalar::U64, Scalar::U8);
            b->store({.address = stored_at, .scalar = Scalar::U8, .align = 1},
                     stored);
        }
        return true;
    }
    if (is_vector_kind(record(t).kind) &&
        is_vector_kind(record(source_type).kind)) {
        Wide to_w = wide_kind(record(t).operand);
        Wide from_w = wide_kind(record(source_type).operand);
        /* (a bool vector is a bit a lane: not this byte-wise store) */
        /* (nor a bool source, which load_lane reads by the byte) */
        if ((from_w == Wide::Half || from_w == Wide::Bfloat) &&
            !bool_vector(t) && !bool_vector(source_type) &&
            scalar_of(record(t).operand, to)) {
            Address source;
            if (!materialize(operand, source))
                return false;
            bool floating = ::codegen::gen::scalar_is_float(to);
            uint64_t out = ::codegen::gen::scalar_size(to);
            for (uint64_t i = 0; i < record(t).bound; i++) {
                Address lane_in = {
                    .at = b->offset(source.at, static_cast<int64_t>(i * 2)),
                    .align = align_at(source.align, i * 2)};
                Scalar target_scalar = Scalar::F32;
                if (floating)
                    target_scalar = to;
                Value v = half_to_float(from_w, lane_in, target_scalar);
                if (!v)
                    return false;
                if (!floating)
                    v = b->convert(v, Scalar::F32, to);
                b->store(
                    {.address = b->offset(x.at, static_cast<int64_t>(i * out)),
                     .scalar = to,
                     .align = align_at(x.align, i * out)},
                    v);
            }
            return true;
        }
        if ((to_w == Wide::Half || to_w == Wide::Bfloat) &&
            scalar_of(record(source_type).operand, from)) {
            Address source;
            if (!materialize(operand, source))
                return false;
            bool floating = ::codegen::gen::scalar_is_float(from);
            /* (through F32 a wide integer would round twice) */
            if (!floating && to_w == Wide::Bfloat &&
                ::codegen::gen::scalar_size(from) > 2)
                return refuse("a conversion of this vector");
            Scalar src_s = Scalar::F32;
            if (floating)
                src_s = from;
            for (uint64_t i = 0; i < record(t).bound; i++) {
                Value v = load_lane(source, from, i);
                if (!floating)
                    v = b->convert(v, from, Scalar::F32);
                Address lane_out = {
                    .at = b->offset(x.at, static_cast<int64_t>(i * 2)),
                    .align = align_at(x.align, i * 2)};
                if (!round_half(lane_out, to_w, v, src_s))
                    return false;
            }
            return true;
        }
    }
    if (!vector(t) || !vector(source_type) ||
        !scalar_of(record(t).operand, to) ||
        !scalar_of(record(source_type).operand, from))
        return refuse("a conversion of this vector");
    Address source;
    if (!materialize(operand, source))
        return false;
    uint64_t in = ::codegen::gen::scalar_size(from);
    uint64_t out = ::codegen::gen::scalar_size(to);
    uint32_t code = 0;
    if (r.target == vir::Target::X8664linux && in == 1 && out == 2 &&
        !::codegen::gen::scalar_is_signed(from) && a.size_of_type(t) == 16 &&
        x.align >= 8 && ::codegen::x64_operator_named("punpcklbw", -1, &code)) {
        Value eight = b->load({.address = source.at,
                               .scalar = Scalar::U64,
                               .align = align_at(source.align, 0)});
        /* (punpcklbw reads the low halves: the splat's) */
        Value low = b->splat(eight);
        Value zero = b->splat(b->integer(vir::Type::I64, 0));
        b->store_vector(x.at, b->x86(vir::Type::I64x2, low, zero, code),
                        x.align);
        return true;
    }
    for (uint64_t i = 0; i < a.size_of_type(t) / out; i++) {
        Value v = b->load(
            {.address = b->offset(source.at, static_cast<int64_t>(i * in)),
             .scalar = from,
             .align = align_at(source.align, i * in)});
        Value stored_at = b->offset(x.at, static_cast<int64_t>(i * out));
        Value stored = b->convert(v, from, to);
        b->store({.address = stored_at,
                  .scalar = to,
                  .align = align_at(x.align, i * out)},
                 stored);
    }
    return true;
}

/* [dcl.init.aggr]/5.1: the `this` a default member initializer of an
   aggregate's element was analysed with (n.b) is the aggregate being
   initialized */
bool Emitter::bind_aggregate_this(const SemanticNode &n)
{
    if (!aggregate_object)
        return refuse("a default member initializer with no aggregate object");
    Local self;
    self.entity = n.declared_or_none_b();
    self.place = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(self.place, aggregate_object);
    locals.append(self);
    return true;
}

/* [ext:gnu_vector_size] a 16-byte vector of 4 or 2 lanes built in a register
   (zero, the listed lanes inserted) and stored whole: the lanes written one by
   one are not forwarded to the load of the vector that follows.  False when
   the lanes are of another shape (the caller writes them to memory) */
bool Emitter::vector_literal(const Address &x, QualifiedType element,
                             NodeList items, uint32_t count)
{
    Scalar lane = Scalar::I64;
    if (!scalar_of(element, lane) || lane == Scalar::Ptr ||
        ::codegen::gen::scalar_size(lane) < 4)
        return false;
    if (count > 16 / ::codegen::gen::scalar_size(lane))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        Scalar given = Scalar::I64;
        if (!scalar_of(node(items[i]).type, given) || given != lane)
            return false;
    }
    vir::Type t = asm_lanes(lane);
    Value zero = b->integer(::codegen::gen::scalar_type(lane), 0);
    if (::codegen::gen::scalar_is_float(lane))
        zero = b->floating(::codegen::gen::scalar_type(lane), 0.0);
    Value v = b->splat_lanes(t, zero);
    for (uint32_t i = 0; i < count; i++) {
        Value item = value(items[i]);
        if (!item)
            return false;
        v = b->insert_lane(t, v, item, i);
    }
    b->store_vector(x.at, v, x.align);
    return true;
}

bool Emitter::initialize_list(const Address &x, QualifiedType t,
                              const SemanticNode &n)
{
    auto initializer_list_node = n.as<SemanticNode::Kind::InitializerList>();
    const Type &k = record(t);
    uint64_t size = a.size_of_type(t);
    NodeList items = a.semantics.nodes(initializer_list_node.elements_first());
    if (k.kind == Type::Kind::Array) {
        /* [dcl.init.aggr]/5: the elements without an initializer are
           value-initialized, which for these is zero */
        uint64_t element = a.size_of_type(k.operand);
        if (!element)
            return refuse("an array of an incomplete type");
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
            Address at = {
                .at = b->offset(x.at, static_cast<int64_t>(i * element)),
                .align = align_at(x.align, i * element)};
            if (!initialize(at, k.operand, items[i]))
                return false;
            built_element(k.operand, at.at);
        }
        QualifiedType destructible;
        if (initializer_list_node.elements_count() * element < size &&
            a.emitted_destructor(k.operand, destructible))
            return refuse("an array list shorter than its destructible array");
        if (initializer_list_node.elements_count() * element < size &&
            a.holds_data_member_pointer(k.operand))
            return refuse("a zero-initialized pointer to data member");
        if (initializer_list_node.elements_count() * element < size)
            b->fill(b->offset(x.at, static_cast<int64_t>(
                                        initializer_list_node.elements_count() *
                                        element)),
                    align_at(x.align,
                             initializer_list_node.elements_count() * element),
                    0, size - initializer_list_node.elements_count() * element);
        return true;
    }
    if (vector(t)) {
        /* [ext:gnu_vector_size] the lanes in order, the rest zero; or one
           vector, the whole value */
        if (initializer_list_node.elements_count() == 1 &&
            vector(node(items[0]).type))
            return initialize(x, t, items[0]);
        uint64_t element = a.size_of_type(k.operand);
        /* the lanes that are zero constants are the fill itself: one store
           of the whole vector (what _mm256_setzero_si256 is), not lane
           stores that the load of the vector cannot be forwarded from */
        bool all_zero = true;
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
            const SemanticNode *lane = &node(items[i]);
            /* (an int zero converted to the lane's type) */
            while (lane->kind == SemanticNode::Kind::Conversion)
                lane =
                    &node(lane->as<SemanticNode::Kind::Conversion>().operand());
            all_zero = all_zero && lane->kind == SemanticNode::Kind::Constant &&
                       lane->evaluation == Constness::Constant &&
                       !lane->as<SemanticNode::Kind::Constant>().constant();
        }
        if (all_zero || initializer_list_node.elements_count() * element < size)
            b->fill(x.at, x.align, 0, size);
        if (all_zero)
            return true;
        if (size == 16 && x.align >= 8 &&
            integer_vector(16) != vir::Type::Void &&
            vector_literal(x, k.operand, items,
                           initializer_list_node.elements_count()))
            return true;
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
            Scalar lane = Scalar::I64;
            if (!scalar_of(node(items[i]).type, lane))
                return refuse("a vector list of vectors");
            Address at = {
                .at = b->offset(x.at, static_cast<int64_t>(i * element)),
                .align = align_at(x.align, i * element)};
            if (!initialize(at, k.operand, items[i]))
                return false;
        }
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return refuse("a list for what is not a class or array");
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count)
        return refuse("a list of a class with virtual bases");
    /* (restored when the list is done; a failure ends the function) */
    Value enclosing = aggregate_object;
    aggregate_object = x.at;
    if (c.union_) {
        /* [dcl.init.aggr]/19: one member, the first or the designated one
           (n.a), at the start; the bytes beyond it zero, as C's */
        EntityIndex chosen;
        if (n.as<SemanticNode::Kind::InitializerList>().union_member())
            chosen = n.entity_a();
        else {
            const sema::Class union_class = a.class_of(k.entity);
            for (sema::Field m : union_class.members())
                if (!chosen && a.initializer_member(a.field_of(m)))
                    chosen = m;
        }
        if (initializer_list_node.elements_count() != 1 || !chosen ||
            a.entity_table[chosen].bit_field || a.holds_data_member_pointer(t))
            return refuse("a list of a union not built yet");
        b->fill(x.at, x.align, 0, size);
        bool ok = initialize(x, a.entity_table[chosen].type, items[0]);
        aggregate_object = enclosing;
        return ok;
    }
    Optional<sema::Class> complete = list_complete;
    uint64_t at_offset = list_offset;
    list_complete = {};
    list_offset = 0;
    if (!complete) {
        complete = a.class_of(k.entity);
        at_offset = 0;
    }
    uint32_t i = 0;
    const sema::Class walked_class = a.class_of(k.entity);
    for (sema::Field m : walked_class.members()) {
        const Entity &member = a.entity_table[m];
        /* [class.bit]/2: an unnamed bit-field is no member */
        if (member.bit_field && !a.initializer_member(a.field_of(m)))
            continue;
        if (i >= initializer_list_node.elements_count())
            return refuse("a list shorter than the class");
        if (member.bit_field) {
            Scalar field = Scalar::I64;
            uint64_t at_byte = member.details().offset;
            Address at = {.at = b->offset(x.at, static_cast<int64_t>(at_byte)),
                          .align = 1};
            bool is_volatile =
                t.cv().has(cv_volatile) || member.type.cv().has(cv_volatile);
            Place p;
            if (!scalar_of(member.type, field) ||
                !bit_field_place(m, at, field, is_volatile, p))
                return refuse("a bit-field of an odd shape");
            Value v = value(items[i++]);
            if (!v)
                return false;
            b->store(p, v);
            continue;
        }
        uint64_t offset = member.details().offset;
        Address at = {.at = b->offset(x.at, static_cast<int64_t>(offset)),
                      .align = align_at(x.align, offset)};
        if (member.base_subobject) {
            list_complete = complete;
            list_offset = at_offset + offset;
        }
        bool ok = initialize(at, member.type, items[i++]);
        list_complete = {};
        list_offset = 0;
        if (!ok)
            return false;
        built_element(member.type, at.at);
    }
    if (c.details().dynamic &&
        !constant_table_pointer(x, a.class_of(k.entity), complete.value(),
                                at_offset))
        return false;
    aggregate_object = enclosing;
    return true;
}

/* [basic.start.static]/2, [abi:class-types]: a constant dynamic object's
   virtual table pointer is part of its value, no constructor storing it: the
   address point, in the complete object's table, of the group at this
   subobject */
bool Emitter::constant_table_pointer(const Address &x, sema::Class k,
                                     sema::Class complete, uint64_t offset)
{
    Optional<const DynamicClass &> dynamic = a.dynamic_of(k);
    /* (a primary base's list stores it) */
    if (!dynamic || dynamic->primary_base)
        return true;
    Optional<const DynamicClass &> whole = a.dynamic_of(complete);
    if (!whole || a.entity_table[complete].details().virtual_base_count)
        return refuse("a constant object's virtual table pointer");
    uint32_t group = 0;
    while (group < whole->group_count &&
           a.vtable_groups[whole->first_group + group].offset != offset)
        group++;
    if (group == whole->group_count)
        return refuse("a constant object's virtual table pointer");
    int64_t point = 0;
    SymbolIndex symbol = r.unit.address_point(complete, group, &point);
    if (!symbol)
        return refuse("a virtual table not emitted");
    b->store({.address = x.at, .scalar = Scalar::Ptr, .align = 8},
             b->offset(b->symbol_address(symbol.index), point));
    return true;
}

bool Emitter::construct(const SemanticNode &n, Value object, Value vtt)
{
    auto construct_node = n.as<SemanticNode::Kind::Construct>();
    sema::Function ctor = n.function_b();
    const Entity &f = a.entity_table[ctor];
    /* [expr.const]/13: its object is a value, no call is made */
    if (f.immediate)
        return refuse("a construction by an immediate constructor");
    NodeList items = a.semantics.nodes(construct_node.arguments_first());
    const Type &k = record(n.type);
    if (k.kind != Type::Kind::ClassType)
        return refuse("a construction of what is not a class");
    EntityIndex klass = k.entity;
    /* [intro.object]/8: an empty class subobject may share its byte with
       another object: nothing to zero or copy */
    bool empty = a.empty_class(a.class_of(klass));
    const Type &ft = record(f.type);
    if (f.implicit && ft.parameter_count == 0) {
        /* [dcl.init]/8.2: zero-initialized first (value-initialization) */
        if (n.op && !empty) {
            if (a.holds_data_member_pointer(n.type))
                return refuse("a zero-initialized pointer to data member");
            b->fill(object, align_of(n.type), 0,
                    a.entity_table[klass].details().data_size);
        }
        /* [class.default.ctor]/3: a trivial one performs nothing, and
           clang makes no code for it */
        if (f.trivial)
            return true;
    } else if (n.op) {
        return refuse("a zero-initialization beside a user constructor");
    }
    /* [class.copy.ctor]/11: an implicit copy or move constructor of a
       trivially copyable class copies the object's bytes where it is
       called */
    if (f.implicit && ft.parameter_count == 1 &&
        construct_node.arguments_count() == 1) {
        QualifiedType p0 = a.type_table.parameters(f.type.unqualified())[0];
        const Type &pr = record(p0);
        if ((pr.kind == Type::Kind::LvalueReference ||
             pr.kind == Type::Kind::RvalueReference) &&
            record(pr.operand).kind == Type::Kind::ClassType &&
            record(pr.operand).entity == klass && f.trivial) {
            Value from = reference(items[0]);
            if (!from)
                return false;
            if (!empty)
                b->copy(object, align_of(n.type), from, align_of(n.type),
                        a.entity_table[klass].details().data_size);
            return true;
        }
    }
    /* (asked only where a call is made: asking has the constructor
       emitted) */
    /* (a base's zero-initialization would reach into the complete
       object's virtual bases) */
    if (vtt.id && n.op)
        return refuse("a zero-initialized base with virtual bases");
    SymbolIndex symbol;
    if (vtt.id)
        symbol = r.unit.base_symbol_of(ctor);
    else
        symbol = r.unit.special_symbol_of(ctor);
    if (!symbol)
        return refuse("a constructor without a symbol");
    pending_structor = true;
    call_symbol(b->symbol_address(symbol.index), f.type,
                function_cannot_throw(f), object, items, {}, vtt);
    return !*why;
}

} // namespace cplusplus::codegen::virbuild
