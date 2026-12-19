/* calls: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

Value Emitter::call_symbol(Value callee, QualifiedType function_type,
                           bool non_throwing, Value object, NodeList items,
                           Optional<const Address &> into, Value vtt)
{
    auto mark = cleanups.size();
    /* (an argument's temporaries are the full-expression's) */
    bool outer_extend = extend_arrays;
    extend_arrays = false;
    Signature signature;
    Argument result;
    bool returns = false;
    /* the object evaluated after the arguments (taken before they are:
       theirs are calls of their own) */
    SemanticIndex after = late_object;
    late_object = {};
    int64_t slot_after = late_slot;
    late_slot = -1;
    bool tail = pending_tail;
    pending_tail = false;
    if (tail && instrumented)
        return refused("a musttail call under -finstrument-functions");
    if (tail)
        tails++;
    bool reversed = right_first;
    right_first = false;
    bool returns_this = pending_structor && structors_return_this();
    pending_structor = false;
    bool with_this = object.id != 0 || after;
    OwnedArray<Argument> parameters;
    if (!signature_of(function_type, with_this, signature, result, returns,
                      parameters, vtt.id != 0))
        return refused(signature_reason);
    bool variadic = record(function_type).variadic;
    if (items.size() < parameters.size() ||
        (items.size() > parameters.size() && !variadic))
        return refused("default arguments");
    Address destination;
    bool aggregate = returns && result.aggregate;
    if (aggregate) {
        if (into)
            destination = *into;
        else if (!can_destroy_temporary(result.type))
            return refused("a discarded result with a destructor");
        else
            destination = temporary_object(result.type);
    }
    if (tail && !tail_possible(function_type, result, returns, parameters,
                               non_throwing, items, with_this, vtt.id != 0))
        return {};
    OwnedArray<Value> arguments;
    /* SPEC-vir.md 9.2: the sret pointer first */
    if (aggregate && result.passing.kind == Passing::Kind::Result)
        arguments.append(destination.at);
    size_t object_at = arguments.size();
    if (with_this)
        arguments.append(object);
    if (vtt.id)
        arguments.append(vtt);
    /* the right operand of an assignment written with an operator first
       ([expr.ass]/1): its values held until the left's are appended */
    if (reversed) {
        if (items.size() != 2 || parameters.size() != 2)
            return refused("an assignment operator of other than two "
                           "operands");
        OwnedArray<Value> right;
        if (!argument(parameters[1], items[1], right) ||
            !argument(parameters[0], items[0], arguments))
            return {};
        for (Value v : right)
            arguments.append(v);
    }
    /* [expr.await]/5: the values held before an argument that awaits (the
       object, the arguments before it) go through the frame */
    OwnedArray<size_t> starts;
    for (uint32_t i = 0; !reversed && i < items.size(); i++) {
        starts.append(arguments.size());
        OwnedArray<Address> held;
        OwnedArray<size_t> held_at;
        OwnedArray<Scalar> held_scalar;
        if (contains_await(items[i])) {
            if (with_this && !after) {
                held.append(await_spill(arguments[object_at], Scalar::Ptr));
                held_at.append(object_at);
                held_scalar.append(Scalar::Ptr);
            }
            for (uint32_t j = 0; j < i && j < parameters.size(); j++) {
                if (parameters[j].aggregate)
                    continue;
                held.append(
                    await_spill(arguments[starts[j]], parameters[j].scalar));
                held_at.append(starts[j]);
                held_scalar.append(parameters[j].scalar);
            }
        }
        struct Reload {
            Emitter &e;
            OwnedArray<Value> &arguments;
            OwnedArray<Address> &held;
            OwnedArray<size_t> &at;
            OwnedArray<Scalar> &scalar;
            void run()
            {
                for (size_t k = 0; k < held.size(); k++)
                    arguments[at[k]] = e.await_reload(held[k], scalar[k]);
            }
        };
        Reload reload{.e = *this,
                      .arguments = arguments,
                      .held = held,
                      .at = held_at,
                      .scalar = held_scalar};
        if (i >= parameters.size()) {
            /* [expr.call]/12: through the ellipsis, already promoted */
            Scalar s = Scalar::I64;
            if (!scalar_of(node(items[i]).type, s)) {
                Argument x;
                if (!argument_of(node(items[i]).type, false, x) ||
                    !x.aggregate || x.indirect)
                    return refused("a variadic argument that is not a scalar");
                if (!class_argument(x, items[i], arguments))
                    return {};
                reload.run();
                signature.parameter(x.passing, true);
                continue;
            }
            Value v = value(items[i]);
            if (!v)
                return {};
            signature.parameter(s, true);
            arguments.append(b->to_piece(v, s));
            reload.run();
            continue;
        }
        if (i == 0 && first_argument_override) {
            /* a coroutine frame's size: the allocation function's first
               argument, known to the lowering alone */
            arguments.append(
                b->to_piece(first_argument_override, parameters[0].scalar));
            continue;
        }
        if (!argument(parameters[i], items[i], arguments))
            return {};
        reload.run();
    }
    if (after) {
        object = value(after);
        if (!object)
            return {};
        arguments[object_at] = object;
        if (slot_after >= 0)
            callee = virtual_callee(object, slot_after);
    }
    if (tail && r.windows) {
        /* [ext:clang_musttail] the arguments by the address of a copy are
           copied (all made already) to the caller's own incoming copies,
           which the callee is given; the prototypes are the same */
        uint32_t first = 0;
        if (with_this)
            first++;
        if (vtt.id)
            first++;
        for (uint32_t i = 0; i < parameters.size(); i++) {
            const Argument &p = parameters[i];
            if (!p.aggregate || p.indirect ||
                p.passing.kind != Passing::Kind::Memory)
                continue;
            if (first + i >= memory_parameters.size() ||
                !memory_parameters[first + i].id)
                return refused("a musttail call to a function of another "
                               "prototype");
            Address to = {.at = memory_parameters[first + i],
                          .align = align_of(p.type)};
            Address from = {.at = arguments[object_at + first + i],
                            .align = align_of(p.type)};
            if (to.at.id != from.at.id)
                copy_object(to, from, p.type);
            arguments[object_at + first + i] = to.at;
        }
    }
    /* the callee owns the arguments it destroys from here on; the pad has
       the temporaries the arguments made ([except.ctor]/3) */
    forget(mark, [](const Cleanup &c) { return c.argument; });
    extend_arrays = outer_extend;
    Label pad;
    if (tail) {
        /* the frame is gone when the callee runs: nothing may be left to
           destroy, here or in a pad */
        if (!cleanups.empty() || has_epilogue || !tries.empty())
            return refused("a musttail return with objects to destroy");
        b->musttail_next();
    } else if (cleanup_pad_set) {
        pad = cleanup_pad;
        cleanup_pad_set = false;
    } else if (r.exceptions && !non_throwing && !unwind_pad(pad)) {
        return refused("a call that may throw where an exception needs a "
                       "landing pad");
    }
    /* (set around this call only: the arguments' calls chose their own) */
    b->unwind_to(pad);
    if (returns_this) {
        /* declared as the callee has it (the inliner's match), not used */
        signature.result(Scalar::Ptr);
        b->call(callee, signature, arguments.data(), arguments.size(),
                Scalar::Ptr, true);
        b->unwind_to({});
        return {};
    }
    if (!aggregate) {
        Value v = b->call(callee, signature, arguments.data(), arguments.size(),
                          result.scalar, returns);
        b->unwind_to({});
        if (!returns)
            return {};
        return v;
    }
    std::array<Value, 4> pieces;
    b->call(callee, signature, arguments.data(), arguments.size(),
            &result.passing, pieces.data());
    b->unwind_to({});
    if (result.passing.kind == Passing::Kind::Registers) {
        b->store_pieces(result.passing, destination.at, destination.align,
                        pieces.data());
    }
    if (!into)
        temporary_made(result.type, destination.at);
    return destination.at;
}

bool Emitter::argument(const Argument &p, SemanticIndex item,
                       OwnedArray<Value> &out)
{
    if (p.aggregate)
        return class_argument(p, item, out);
    QualifiedType to;
    Value v;
    if (referee_of(p.type, to))
        v = reference(item);
    else
        v = value(item);
    if (!v)
        return false;
    out.append(b->to_piece(v, p.scalar));
    return true;
}

/* whether none of the arguments goes on the stack (AAPCS64's x0-x7 and
   v0-v7, System V's six and eight), counted on the safe side */
bool Emitter::arguments_in_registers(const OwnedArray<Argument> &parameters,
                                     bool with_this, bool vtt) const
{
    uint32_t general = 0, vector = 0;
    if (with_this)
        general++;
    if (vtt)
        general++;
    for (const Argument &p : parameters) {
        if (p.aggregate) {
            /* (a 16-byte aligned one may skip a register) */
            if (p.passing.align > 8)
                general++;
            for (uint32_t i = 0; i < p.passing.pieces; i++) {
                if (p.passing.classes[i] == vir::VirClassInt)
                    general++;
                else
                    vector++;
            }
        } else if (::codegen::gen::scalar_is_float(p.scalar)) {
            vector++;
        } else {
            general++;
        }
    }
    uint32_t limit = 8;
    if (r.target == vir::Target::X8664linux)
        limit = 6;
    return general <= limit && vector <= 8;
}

/* [ext:clang_musttail]: the cases the targets' tail jumps cover without
   anything of this frame reaching the callee */
bool Emitter::tail_possible(QualifiedType function_type, const Argument &result,
                            bool returns,
                            const OwnedArray<Argument> &parameters,
                            bool non_throwing, NodeList items, bool with_this,
                            bool vtt)
{
    const Entity &own = a.entity_table[r.function];
    if (r.exceptions && !non_throwing && function_cannot_throw(own))
        return refuse("a musttail call that needs a terminate pad");
    /* (Windows x64: the stack arguments go to the caller's own words, and a
       parameter by the address of a copy to the caller's own copy) */
    if (record(function_type).variadic ||
        (!r.windows && r.target != vir::Target::X8664linux &&
         !arguments_in_registers(parameters, with_this, vtt)))
        return refuse("a musttail call with arguments on the stack");
    if (returns && result.aggregate &&
        result.passing.kind != Passing::Kind::Registers)
        return refuse("a musttail call with a result in memory");
    for (uint32_t i = 0; i < parameters.size(); i++) {
        const Argument &p = parameters[i];
        bool own_copy =
            r.windows && !p.indirect && p.passing.kind == Passing::Kind::Memory;
        if (p.aggregate && !own_copy &&
            (p.indirect || p.passing.kind != Passing::Kind::Registers))
            return refuse("a musttail call with a class argument in memory");
        QualifiedType to;
        if (!p.aggregate && referee_of(p.type, to) &&
            node(items[i]).category == ValueCategory::Prvalue)
            return refuse("a musttail call with a temporary argument");
    }
    return true;
}

bool Emitter::class_argument(const Argument &p, SemanticIndex item,
                             OwnedArray<Value> &out)
{
    /* an lvalue's bytes read where they are (a copy of a trivially
       copyable class, [class.copy.ctor]/14) into registers; in memory the
       callee owns the object it is given, so the bytes go to a temporary */
    const SemanticNode &n = node(item);
    Address x;
    Optional<const Saved &> kept = saved_node(item);
    if (kept && kept->address.at && !a.destroyed_by_callee(p.type)) {
        /* a placement argument made once ([expr.new]/28): that object */
        x = kept->address;
    } else if (n.kind == SemanticNode::Kind::Entity && n.op) {
        /* a parameter handed on (an inheriting constructor's, a closure's
           __invoke's): the object the caller made, no copy */
        QualifiedType element;
        bool relocated = a.destroyed_by_callee(p.type);
        if (!p.indirect && !relocated && a.emitted_destructor(p.type, element))
            return refuse("an argument temporary with a destructor");
        if (!address_of(item, x))
            return false;
        /* ([[clang::trivial_abi]]: handed on by its bytes, and the callee
           alone destroys it, as clang's) */
        for (Cleanup &c : cleanups)
            if (relocated && c.object.id == x.at.id)
                c.handed_on = true;
        /* (a half's piece is 4 bytes: only from a temporary's whole word) */
    } else if (!p.indirect && p.passing.kind == Passing::Kind::Registers &&
               p.passing.size != 2 &&
               n.kind == SemanticNode::Kind::Conversion &&
               n.conversion() == ConversionKind::LvalueToRvalue &&
               !node(n.as<SemanticNode::Kind::Conversion>().operand())
                    .type.cv()
                    .has(cv_volatile) &&
               !folded_wide(n.as<SemanticNode::Kind::Conversion>().operand())) {
        if (!address_of(n.as<SemanticNode::Kind::Conversion>().operand(), x))
            return false;
    } else {
        /* ([[clang::trivial_abi]]: the callee destroys it, the caller only
           if an exception leaves before the call) */
        bool callee = a.destroyed_by_callee(p.type);
        if (!callee && !can_destroy_temporary(p.type))
            return refuse("an argument temporary with a destructor");
        x = temporary_object(p.type);
        if (!initialize(x, p.type, item))
            return false;
        Cleanup c;
        if (!callee) {
            temporary_made(p.type, x.at);
        } else if (cleanup_of(p.type, x.at, c)) {
            c.eh_only = true;
            c.argument = true;
            cleanups.append(c);
        }
    }
    if (p.indirect || p.passing.kind != Passing::Kind::Registers) {
        out.append(x.at);
        return true;
    }
    std::array<Value, 4> pieces;
    b->load_pieces(p.passing, x.at, x.align, pieces.data());
    for (uint32_t i = 0; i < p.passing.pieces; i++)
        out.append(pieces[i]);
    return true;
}

bool Emitter::can_destroy_temporary(QualifiedType t) const
{
    QualifiedType element;
    return !a.emitted_destructor(t, element) || full_expression;
}

void Emitter::temporary_made(QualifiedType t, Value object)
{
    Cleanup c;
    if (!cleanup_of(t, object, c))
        return;
    /* [expr.log.and], [expr.cond]: made on this path alone */
    if (branches) {
        if (!clears_flags)
            needs_flags = true;
        c.flag = b->slot(1, 1);
        temporary_flags.append(c.flag);
        b->store({.address = c.flag, .scalar = Scalar::U8, .align = 1},
                 b->integer(vir::Type::I32, 1));
    }
    cleanups.append(c);
}

SemanticIndex Emitter::bound_temporary(SemanticIndex index) const
{
    bool through_base = false;
    for (;;) {
        const SemanticNode &root = node(index);
        /* [expr.ref]/6.2: a member of a class prvalue, or of such one */
        if (root.kind == SemanticNode::Kind::Member &&
            (node(root.as<SemanticNode::Kind::Member>().object()).category ==
                 ValueCategory::Prvalue ||
             node(root.as<SemanticNode::Kind::Member>().object()).kind ==
                 SemanticNode::Kind::Member)) {
            index = root.as<SemanticNode::Kind::Member>().object();
            continue;
        }
        if (root.kind != SemanticNode::Kind::Indirection)
            return index;
        const SemanticNode &operand =
            node(root.as<SemanticNode::Kind::Indirection>().operand());
        /* a base class subobject, *(Base *)&temporary */
        if (operand.kind == SemanticNode::Kind::Conversion &&
            operand.conversion() == ConversionKind::DerivedToBase &&
            node(operand.as<SemanticNode::Kind::Conversion>().operand()).kind ==
                SemanticNode::Kind::Address) {
            index = node(operand.as<SemanticNode::Kind::Conversion>().operand())
                        .as<SemanticNode::Kind::Address>()
                        .operand();
            through_base = true;
            continue;
        }
        /* [class.temporary]/6.6: a cast to a reference, *&prvalue */
        if (operand.kind == SemanticNode::Kind::Address &&
            operand.as<SemanticNode::Kind::Address>().operand()) {
            if (node(operand.as<SemanticNode::Kind::Address>().operand())
                    .category == ValueCategory::Prvalue)
                return operand.as<SemanticNode::Kind::Address>().operand();
            if (node(operand.as<SemanticNode::Kind::Address>().operand())
                    .kind == SemanticNode::Kind::Indirection) {
                index = operand.as<SemanticNode::Kind::Address>().operand();
                continue;
            }
        }
        if (operand.category == ValueCategory::Prvalue &&
            (through_base || in_memory(operand.type)) &&
            record(operand.type).kind == Type::Kind::ClassType)
            return root.as<SemanticNode::Kind::Indirection>().operand();
        return index;
    }
}

bool Emitter::materialize(SemanticIndex index, Address &x)
{
    const SemanticNode &n = node(index);
    bool extended = take_extended(index);
    if (!extended && !can_destroy_temporary(n.type))
        return refuse("a temporary with a destructor");
    x = temporary_object(n.type);
    if (!initialize(x, n.type, index))
        return false;
    auto mark = cleanups.size();
    temporary_made(n.type, x.at);
    if (extended && cleanups.size() > mark)
        cleanups.back().extended = true;
    return true;
}

Value Emitter::reference(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    /* [dcl.fct.default]/5: bound at the call, whose builtins it reads */
    if (n.kind == SemanticNode::Kind::DefaultArgument) {
        CallSite site(*this, n);
        return reference(
            n.as<SemanticNode::Kind::DefaultArgument>().initializer());
    }
    SemanticIndex bound = index;
    if (n.kind == SemanticNode::Kind::BindReference)
        bound = n.as<SemanticNode::Kind::BindReference>().operand();
    const SemanticNode &o = node(bound);
    if (o.category != ValueCategory::Prvalue) {
        Address x;
        if (!address_of(bound, x))
            return {};
        return x.at;
    }
    for (SemanticIndex i : static_bindings)
        if (i == index)
            return static_bound(bound);
    /* [dcl.init.ref]/5.3: a temporary materialized from the prvalue; its
       lifetime is the reference's ([class.temporary]/6), the function's
       for a slot */
    Scalar s = Scalar::I64;
    if (in_memory(o.type) || record(o.type).kind == Type::Kind::Array) {
        Address x;
        if (!materialize(bound, x))
            return {};
        return x.at;
    }
    if (!scalar_of(o.type, s))
        return refused("a reference bound to a prvalue of this type");
    Value v = value(bound);
    if (!v)
        return {};
    uint32_t size = ::codegen::gen::scalar_size(s);
    Place slot = {.address = b->slot(size, size), .scalar = s, .align = size};
    b->store(slot, v);
    return slot.address;
}

Value Emitter::constant(Scalar s, uint64_t value)
{
    if (s == Scalar::Ptr)
        return b->integer(vir::Type::Ptr, 0);
    if (s == Scalar::F32 || s == Scalar::F64) {
        double d = floating_value(value);
        if (d != d) {
            /* (the bits, which a conversion of the number would quiet) */
            if (s == Scalar::F64)
                return b->bitcast(
                    b->integer(vir::Type::I64, static_cast<int64_t>(value)),
                    vir::Type::F64);
            uint64_t narrow = ((value >> 32) & 0x80000000U) | 0x7f800000U |
                              ((value >> 29) & 0x7fffffU);
            return b->bitcast(
                b->integer(vir::Type::I32, static_cast<int64_t>(narrow)),
                vir::Type::F32);
        }
        return b->floating(::codegen::gen::scalar_type(s), d);
    }
    return b->integer(::codegen::gen::scalar_type(s),
                      static_cast<int64_t>(value));
}

Value Emitter::value(SemanticIndex index)
{
    if (Optional<const Saved &> x = saved_node(index); x && x->value)
        return x->value;
    const SemanticNode &n = node(index);
    if (n.category != ValueCategory::Prvalue)
        return refused("a glvalue where a value is read");
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refused("a value that is not a scalar");
    switch (n.kind) {
    case SemanticNode::Kind::Await:
        if (!await_begin(n))
            return {};
        return value(n.as<SemanticNode::Kind::Await>().resume());
    case SemanticNode::Kind::VaArg: {
        Address from;
        if (!va_argument(n, from))
            return {};
        return b->load({.address = from.at, .scalar = s, .align = from.align});
    }
    case SemanticNode::Kind::Constant: {
        auto constant_node = n.as<SemanticNode::Kind::Constant>();
        if (n.evaluation != Constness::Constant) {
            /* [lex.fcon] Apple's long double literal outside double's
               range: rounded here */
            if (apple_long_double(n.type)) {
                OwnedBuffer spelled;
                a.token_spelling(n.at, spelled.get());
                size_t length = spelled.size();
                if (length && (spelled.data()[length - 1] == 'l' ||
                               spelled.data()[length - 1] == 'L'))
                    return b->floating(
                        vir::Type::F64,
                        common::softfloat_to_double(
                            common::softfloat_parse_with_precision(
                                spelled.data(), length - 1, 53)));
            }
            return refused("a constant whose value analysis does not know");
        }
        if (data_member_pointer(n.type)) {
            /* [expr.type.conv]/2: T() of a pointer to member is null */
            if (!constant_node.constant())
                return b->integer(::codegen::gen::scalar_type(s), -1);
            return refused("a constant pointer to member");
        }
        return constant(s, constant_node.constant());
    }
    case SemanticNode::Kind::Conversion:
        return conversion(n);
    case SemanticNode::Kind::Zero:
        /* [dcl.init]/6.1: a scalar's zero */
        if (data_member_pointer(n.type))
            return b->integer(::codegen::gen::scalar_type(s), -1);
        if (s == Scalar::Ptr)
            return b->integer(vir::Type::Ptr, 0);
        if (s == Scalar::F32 || s == Scalar::F64)
            return b->floating(::codegen::gen::scalar_type(s), 0);
        return b->integer(::codegen::gen::scalar_type(s), 0);
    case SemanticNode::Kind::MemberPointer: {
        if (!data_member_pointer(n.type))
            return refused("a pointer to member function");
        return b->integer(
            ::codegen::gen::scalar_type(s),
            static_cast<int64_t>(a.member_pointer_offset(n.field_a())));
    }
    case SemanticNode::Kind::Unary: {
        auto unary_node = n.as<SemanticNode::Kind::Unary>();
        Value v = value(unary_node.operand());
        if (!v)
            return {};
        switch (preprocessing_op_or_punc_primary(n.operator_token())) {
        case PreprocessingOpOrPunc::Plus:
            return v;
        case PreprocessingOpOrPunc::Minus:
            return b->negate(v);
        case PreprocessingOpOrPunc::Tilde:
            return b->binary(::codegen::gen::Binary::Xor, v,
                             b->integer(v.type, -1), false, false);
        case PreprocessingOpOrPunc::Exclamation:
            return b->compare(Compare::Eq, v, b->integer(v.type, 0), false);
        default:
            return refused("a unary operator");
        }
    }
    case SemanticNode::Kind::Address: {
        /* [expr.unary.op]/3: the address of the object or function */
        Address x;
        if (!address_of(n.as<SemanticNode::Kind::Address>().operand(), x))
            return {};
        return x.at;
    }
    case SemanticNode::Kind::NewObject:
        return new_object(n);
    case SemanticNode::Kind::ArraySize:
        return array_size(n);
    case SemanticNode::Kind::VariableSize: {
        Value bytes = variable_size(n);
        if (!bytes)
            return {};
        return b->convert(bytes, Scalar::U64, s);
    }
    case SemanticNode::Kind::ArrayCount:
        if (!array_count)
            return refused("an array count outside new or delete");
        return b->convert(array_count, Scalar::U64, s);
    case SemanticNode::Kind::ArrayIndex:
        if (!array_index)
            return refused("an array index outside an array loop");
        return b->convert(array_index, Scalar::I64, s);
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer: {
        CallSite site(*this, n);
        size_t mark = locals.size();
        Value v;
        /* (a default argument's second operand is its call site, not a
           `this`) */
        if (n.kind == SemanticNode::Kind::DefaultArgument ||
            bind_aggregate_this(n))
            v = value(n.children()[0]);
        locals.resize(mark);
        return v;
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        Address x;
        if (n.op > 1 || !complex(node(complex_part_node.operand()).type))
            return refused("a part of this complex");
        if (!object_bytes(complex_part_node.operand(), x))
            return {};
        uint64_t at = n.op * a.size_of_type(n.type);
        return b->load({.address = b->offset(x.at, static_cast<int64_t>(at)),
                        .scalar = s,
                        .align = align_at(x.align, at)});
    }
    case SemanticNode::Kind::SourceLocation: {
        SourceLocationValue made;
        if (!r.unit.source_location(
                n, call_site_at,
                a.function_or_none(a.index_of(call_site_function)), &made))
            return refused("SourceLocation");
        if (!made.reference)
            return constant(s, made.number);
        return b->symbol_address(made.reference);
    }
    case SemanticNode::Kind::LabelAddress: {
        auto label_address_node = n.as<SemanticNode::Kind::LabelAddress>();
        if (!inlined.empty()) {
            refuse("a label's address in an always_inline function");
            return {};
        }
        auto identifier =
            static_cast<uint32_t>(label_address_node.identifier());
        uint32_t reference = r.unit.label_address(identifier);
        if (!reference) {
            refuse("a label address without a label");
            return {};
        }
        /* (a label placed before its address was taken is named now) */
        NamedLabel &named = named_label(identifier);
        if (named.placed && !named.referenced) {
            b->named_label(named.label, reference);
            named.referenced = true;
        }
        return b->symbol_address(reference);
    }
    case SemanticNode::Kind::Allocated:
        if (!allocated)
            return refused("an allocated pointer outside new or delete");
        return allocated;
    case SemanticNode::Kind::Binary:
        return binary(n);
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr:
        return logical(n);
    case SemanticNode::Kind::Conditional:
        return conditional(n);
    case SemanticNode::Kind::Comma:
        if (!discard(n.as<SemanticNode::Kind::Comma>().left()))
            return {};
        return value(n.as<SemanticNode::Kind::Comma>().right());
    case SemanticNode::Kind::StatementExpression: {
        auto statement_expression_node =
            n.as<SemanticNode::Kind::StatementExpression>();
        Value v;
        if (!statement_expression(n, [&] {
                v = value(statement_expression_node.result());
                return v.id != 0;
            }))
            return {};
        return v;
    }
    case SemanticNode::Kind::Subscript: {
        auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
        /* [ext:gnu_vector_size] a prvalue vector's lane */
        Address x;
        if (!vector(node(subscript_node.base()).type) || !subscript(n, x))
            return refused("subscript");
        return b->load({.address = x.at, .scalar = s, .align = x.align});
    }
    case SemanticNode::Kind::Call:
        return call(n);
    case SemanticNode::Kind::VectorShuffle:
        return scalar_builtin(n, s);
    case SemanticNode::Kind::Increment: {
        Place p;
        return increment(n, p);
    }
    default:
        return refused(semantic_kind_name(n.kind));
    }
}

Place Emitter::pair_word(const Address &x, uint32_t word)
{
    Scalar s = Scalar::Ptr;
    if (word)
        s = Scalar::I64;
    return {.address = b->offset(x.at, static_cast<int64_t>(word) * 8),
            .scalar = s,
            .align = 8};
}

/* [abi:member-function-pointers], as the C lowering has it
   (member-pointers.cpp): arm64's virtual function has its vtable offset in
   ptr, adj's low bit set and the this adjustment shifted left by one;
   x86-64's has the offset plus one in ptr and the adjustment in adj */
bool Emitter::initialize_member_function(const Address &x, SemanticIndex init)
{
    const SemanticNode &n = node(init);
    /* (Microsoft's, of a class with one base at most and no virtual
       bases, is the function's address alone: 8 bytes) */
    /* (with more than one base, and no virtual base: the function and an int
       this adjustment, 16 bytes) */
    uint64_t size = member_function_size;
    if (r.windows && size != 8 && size != 16)
        return refuse("a pointer to member function of more than a word");
    auto words = [&](Value ptr, int64_t adj) {
        b->store(pair_word(x, 0), ptr);
        if (!r.windows || size == 16)
            b->store(pair_word(x, 1), b->integer(vir::Type::I64, adj));
        return true;
    };
    switch (n.kind) {
    case SemanticNode::Kind::Zero:
        return words(b->integer(vir::Type::Ptr, 0), 0);
    case SemanticNode::Kind::MemberPointer: {
        const Entity &f = a.entity_table[n.declared_a()];
        if (f.virtual_ && r.windows) {
            SymbolIndex thunk = r.unit.vcall_thunk_of(n.function_a());
            if (!thunk)
                return refuse("a pointer to a virtual member function "
                              "without a thunk");
            return words(b->symbol_address(thunk.index), 0);
        }
        if (f.virtual_) {
            auto slot = static_cast<int64_t>(f.details().vtable_slot) *
                            static_cast<int64_t>(a.pointer_size()) +
                        (1 - adj_shift());
            auto first_operand_10808 = b->convert(
                b->integer(vir::Type::I64, slot), Scalar::I64, Scalar::Ptr);
            auto second_operand_10808 = adj_shift();
            return words(first_operand_10808, second_operand_10808);
        }
        SymbolIndex symbol = r.unit.symbol_of(n.declared_a());
        if (!symbol)
            return refuse("a member function without a symbol");
        return words(b->symbol_address(symbol.index), 0);
    }
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer: {
        CallSite site(*this, n);
        return initialize_member_function(x, n.children()[0]);
    }
    case SemanticNode::Kind::InitializerList: {
        auto initializer_list_node =
            n.as<SemanticNode::Kind::InitializerList>();
        if (!initializer_list_node.elements_count())
            return words(b->integer(vir::Type::Ptr, 0), 0);
        if (initializer_list_node.elements_count() != 1)
            return refuse("a list of a pointer to member function");
        return initialize_member_function(
            x, a.semantics.nodes(initializer_list_node.elements_first())[0]);
    }
    case SemanticNode::Kind::Constant:
        /* [expr.type.conv]/2: T() is the null value */
        if (n.as<SemanticNode::Kind::Constant>().constant())
            break;
        return words(b->integer(vir::Type::Ptr, 0), 0);
    case SemanticNode::Kind::Comma:
        return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
               initialize_member_function(
                   x, n.as<SemanticNode::Kind::Comma>().right());
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
        if (n.category != ValueCategory::Prvalue ||
            !conditional_node.when_true())
            break;
        Counted conditionally(branches);
        Label then = b->label(), otherwise = b->label(), done = b->label();
        if (!condition(conditional_node.condition(), then, otherwise))
            return false;
        b->place(then);
        if (!initialize_member_function(x, conditional_node.when_true()))
            return false;
        b->branch(done);
        b->place(otherwise);
        if (!initialize_member_function(x, conditional_node.when_false()))
            return false;
        b->place(done);
        return true;
    }
    case SemanticNode::Kind::Call:
        if (n.category == ValueCategory::Prvalue)
            return call(n, x).id != 0;
        break;
    case SemanticNode::Kind::Conversion:
        switch (n.conversion()) {
        case ConversionKind::NullMemberPointer:
            return discard(n.as<SemanticNode::Kind::Conversion>().operand()) &&
                   words(b->integer(vir::Type::Ptr, 0), 0);
        case ConversionKind::MemberPointerQualification:
            return initialize_member_function(
                x, n.as<SemanticNode::Kind::Conversion>().operand());
        case ConversionKind::MemberPointerToDerived:
        case ConversionKind::MemberPointerToBase: {
            auto conversion = n.as<SemanticNode::Kind::Conversion>();
            uint64_t from = a.size_of_type(node(conversion.operand()).type);
            /* (Windows x64: a class of one base at most has a word where one
               of more has two.  A base of the latter gets the function
               alone: its pointers carry no adjustment, so it is built in
               full and the adjustment dropped) */
            if (r.windows && member_function_size == 8 && from == 16) {
                Address whole = {.at = b->slot(16, 8), .align = 8};
                member_function_size = from;
                bool built =
                    initialize_member_function(whole, conversion.operand());
                member_function_size = 8;
                if (!built)
                    return false;
                b->copy(x.at, x.align, whole.at, whole.align, 8);
                return true;
            }
            if (!initialize_member_function(x, conversion.operand()))
                return false;
            if (r.windows && member_function_size == 16 && from == 8)
                b->store(pair_word(x, 1), b->integer(vir::Type::I64, 0));
            if (r.windows && member_function_size != 16) {
                if (conversion.offset())
                    return refuse("a pointer to member function moved to "
                                  "another class on Windows x64");
                return true;
            }
            auto by = static_cast<int64_t>(
                          n.as<SemanticNode::Kind::Conversion>().offset()) *
                      (1 + adj_shift());
            if (n.conversion() == ConversionKind::MemberPointerToBase)
                by = -by;
            Place adj = pair_word(x, 1);
            b->store(adj,
                     b->binary(::codegen::gen::Binary::Add, b->load(adj),
                               b->integer(vir::Type::I64, by), false, false));
            return true;
        }
        case ConversionKind::LvalueToRvalue: {
            const SemanticNode &object =
                node(n.as<SemanticNode::Kind::Conversion>().operand());
            if (object.kind == SemanticNode::Kind::Entity) {
                const Entity &v = a.entity_table[object.declared_a()];
                if (v.kind == Entity::Kind::Variable && !v.automatic &&
                    v.usable == Constness::Constant)
                    return refuse("a read of a constant pointer variable");
            }
            Address from;
            if (!address_of(n.as<SemanticNode::Kind::Conversion>().operand(),
                            from))
                return false;
            b->copy(x.at, x.align, from.at, from.align, a.size_of_type(n.type));
            return true;
        }
        default:
            break;
        }
        break;
    default:
        break;
    }
    /* a glvalue's pair */
    if (n.category != ValueCategory::Prvalue) {
        Address from;
        if (!address_of(init, from))
            return false;
        b->copy(x.at, x.align, from.at, from.align, 16);
        return true;
    }
    return refuse("a pointer to member function of this form");
}

/* [abi:member-function-pointers] null: ptr is null and adj is even */
Value Emitter::member_function_test(SemanticIndex index)
{
    Address x;
    if (!object_bytes(index, x))
        return {};
    Value ptr = truth(b->load(pair_word(x, 0)), Scalar::Ptr);
    if (!adj_shift() || r.windows)
        return ptr;
    Value odd = b->binary(::codegen::gen::Binary::And, b->load(pair_word(x, 1)),
                          b->integer(vir::Type::I64, 1), false, false);
    return b->binary(::codegen::gen::Binary::Or, ptr, truth(odd, Scalar::I64),
                     false, false);
}

/* [abi:member-function-pointers] equal if ptr is, and adj is or both are
   null */
Value Emitter::member_function_equality(const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    if (op != PreprocessingOpOrPunc::EqualEqual &&
        op != PreprocessingOpOrPunc::ExclamationEqual)
        return refused("an operator on pointers to member functions");
    Address x, y;
    if (!object_bytes(binary_node.left(), x) ||
        !object_bytes(binary_node.right(), y))
        return {};
    Value p = b->load(pair_word(x, 0)), q = b->load(pair_word(y, 0));
    if (r.windows && a.size_of_type(node(binary_node.left()).type) == 8) {
        Value same = b->compare(Compare::Eq, p, q, false);
        if (op == PreprocessingOpOrPunc::EqualEqual)
            return same;
        return b->compare(Compare::Eq, same, b->integer(same.type, 0), false);
    }
    Value i = b->load(pair_word(x, 1)), j = b->load(pair_word(y, 1));
    if (r.windows) {
        /* (null: the function alone) */
        Value null =
            b->compare(Compare::Eq, p, b->integer(vir::Type::Ptr, 0), false);
        Value adj =
            b->binary(::codegen::gen::Binary::Or,
                      b->compare(Compare::Eq, i, j, false), null, false, false);
        Value equal =
            b->binary(::codegen::gen::Binary::And,
                      b->compare(Compare::Eq, p, q, false), adj, false, false);
        if (op == PreprocessingOpOrPunc::EqualEqual)
            return equal;
        return b->compare(Compare::Eq, equal, b->integer(equal.type, 0), false);
    }
    Value zero = b->integer(vir::Type::I64, 0);
    Value either = b->binary(::codegen::gen::Binary::Or, i, j, false, false);
    Value odd = b->binary(::codegen::gen::Binary::And, either,
                          b->integer(vir::Type::I64, 1), false, false);
    Value null =
        b->compare(Compare::Eq, p, b->integer(vir::Type::Ptr, 0), false);
    if (adj_shift())
        null =
            b->binary(::codegen::gen::Binary::And, null,
                      b->compare(Compare::Eq, odd, zero, false), false, false);
    Value adj =
        b->binary(::codegen::gen::Binary::Or,
                  b->compare(Compare::Eq, i, j, false), null, false, false);
    Value equal =
        b->binary(::codegen::gen::Binary::And,
                  b->compare(Compare::Eq, p, q, false), adj, false, false);
    if (op == PreprocessingOpOrPunc::EqualEqual)
        return equal;
    return b->compare(Compare::Eq, equal, b->integer(equal.type, 0), false);
}

/* [expr.mptr.oper]/6: the object, then the pointer, then the arguments;
   the this adjustment added, and a virtual function read from the adjusted
   object's table */
Value Emitter::member_function_call(const SemanticNode &n,
                                    Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    const SemanticNode &access = node(call_node.callee());
    auto pointed = access.as<SemanticNode::Kind::MemberPointerAccess>();
    QualifiedType pointer = node(pointed.pointer()).type;
    if (!member_function_pointer(pointer))
        return refused("a call through a pointer to member function");
    QualifiedType function_type = record(pointer).operand;
    Value object = value(pointed.object());
    if (!object)
        return {};
    Address pair;
    if (!object_bytes(pointed.pointer(), pair))
        return {};
    /* (its value before the arguments, which may assign the variable) */
    Value ptr = b->load(pair_word(pair, 0));
    if (r.windows) {
        uint64_t size = a.size_of_type(pointer);
        if (size != 8 && size != 16)
            return refused("a pointer to member function of more than a word");
        if (size == 16)
            object = b->offset(object, b->load(pair_word(pair, 1)));
        NodeList own = a.semantics.nodes(call_node.arguments_first());
        return call_symbol(ptr, function_type,
                           record(function_type).non_throwing, object, own,
                           into);
    }
    Value adj = b->load(pair_word(pair, 1));
    Value one = b->integer(vir::Type::I64, 1);
    Value by = adj;
    if (adj_shift())
        by = b->binary(::codegen::gen::Binary::Shr, adj, one, true, false);
    object = b->offset(object, by);
    Place callee = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(callee, ptr);
    Label through_table = b->label(), done = b->label();
    Value flags = adj;
    if (!adj_shift())
        flags = b->convert(ptr, Scalar::Ptr, Scalar::I64);
    Value odd =
        b->binary(::codegen::gen::Binary::And, flags, one, false, false);
    b->branch_if(truth(odd, Scalar::I64), through_table, done);
    b->place(through_table);
    Value table =
        b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    Value slot = b->convert(ptr, Scalar::Ptr, Scalar::I64);
    if (!adj_shift())
        slot = b->binary(::codegen::gen::Binary::Sub, slot, one, false, false);
    Value entry = b->offset(table, slot);
    b->store(callee,
             b->load({.address = entry, .scalar = Scalar::Ptr, .align = 8}));
    b->branch(done);
    b->place(done);
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    Value target = b->load(callee);
    return call_symbol(target, function_type,
                       record(function_type).non_throwing, object, items, into);
}

/* an object holding the bytes of the expression: the glvalue's own, or a
   prvalue's stored */
bool Emitter::object_bytes(SemanticIndex index, Address &x)
{
    const SemanticNode &n = node(index);
    if (n.category != ValueCategory::Prvalue)
        return address_of(index, x);
    if (in_memory(n.type))
        return materialize(index, x);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("a bit cast of what is not built yet");
    Value v = value(index);
    if (!v)
        return false;
    uint32_t size = ::codegen::gen::scalar_size(s);
    x = {.at = b->slot(size, size), .align = size};
    b->store({.address = x.at, .scalar = s, .align = size}, v);
    return true;
}

} // namespace cplusplus::codegen::virbuild
