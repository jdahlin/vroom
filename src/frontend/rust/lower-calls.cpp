/*
 * lower-calls.cpp: calls, the prelude's intrinsics and derives, and the
 * macros that write.
 */
#include "lower.h"

#include "intrinsics.h"

namespace rust
{

/* ---- calls ---- */

/* unnamed: the arguments for a variadic function's ... */
Value FunctionLowering::call(Value callee, List<Type *> parameters,
                             Type *returned, const Value *arguments, Value into,
                             const OwnedArray<Expression *> *unnamed)
{
    Signature signature;
    OwnedArray<Value> pieces;
    crate.add_result(signature, returned);
    Form returned_form = form_of(returned);
    Passing result_passing;
    if (returned_form == Form::Memory) {
        result_passing = crate.passing_of(returned, true);
        if (!into.id)
            into = slot_of(returned);
        if (result_passing.kind == Passing::Kind::Result)
            pieces.append(into);
    }
    for (uint32_t i = 0; i < parameters.count; i++) {
        Type *t = parameters[i];
        crate.add_parameter(signature, t, false);
        switch (form_of(t)) {
        case Form::Nothing:
            break;
        case Form::Scalar:
            pieces.append(b.to_piece(arguments[i], scalar_of(*t)));
            break;
        case Form::Memory: {
            Passing passing = crate.passing_of(t, false);
            if (passing.kind != Passing::Kind::Registers) {
                pieces.append(arguments[i]);
                break;
            }
            std::array<Value, 4> loaded;
            b.load_pieces(passing, arguments[i], program.layout_of(t).align,
                          loaded.data());
            for (uint32_t k = 0; k < passing.pieces; k++)
                pieces.append(loaded[k]);
            break;
        }
        }
    }
    if (unnamed) {
        signature.variadic();
        for (Expression *e : *unnamed) {
            Scalar s = scalar_of(*used_type(e));
            signature.parameter(s, true);
            pieces.append(b.to_piece(evaluate(e), s));
        }
    }
    if (crate.object.is_windows())
        signature.microsoft();
    auto count = pieces.size();
    if (returned_form == Form::Memory) {
        std::array<Value, 4> results;
        b.call(callee, signature, pieces.data(), count, &result_passing,
               results.data());
        if (result_passing.kind == Passing::Kind::Registers)
            b.store_pieces(result_passing, into,
                           program.layout_of(returned).align, results.data());
        return into;
    }
    if (returned_form == Form::Scalar) {
        Scalar s = scalar_of(*returned);
        return b.from_piece(
            b.call(callee, signature, pieces.data(), count, s, true), s);
    }
    b.call(callee, signature, pieces.data(), count, Scalar::I32, false);
    if (returned->is(Type::Kind::Never))
        b.trap();
    return {};
}

Value FunctionLowering::call_function(Type *definition, const Value *arguments,
                                      Value into)
{
    if (definition->function->intrinsic != Intrinsic::None)
        return intrinsic(definition, arguments, into);
    if (definition->function->trait &&
        definition->arguments[0]->is(Type::Kind::Object) &&
        program.object_ref(definition->arguments[0],
                           *definition->function->trait))
        return call_dispatched(definition, arguments, into);
    SignatureTypes signature = program.lowered_signature(definition);
    return call(b.symbol_address(crate.function_symbol(definition)),
                signature.parameters, signature.result, arguments, into,
                nullptr);
}

Value FunctionLowering::call_prelude(const char *name, const Value *arguments,
                                     Value into)
{
    Function *f = program.prelude_function(name);
    return call_function(types.definition(f, {}), arguments, into);
}

/* f(a), of a closure or references to one */
Value FunctionLowering::call_closure(Expression *e, Value into)
{
    Type *t = nullptr;
    Reached at = reach_through(e->left, e->peeled, t);
    if (e->copies_callee && form_of(t) != Form::Nothing) {
        Value copy = slot_of(t);
        store(t, copy, load(t, at.address));
        at.address = copy;
    }
    SignatureTypes signature = program.closure_signature(t);
    OwnedArray<Value> arguments;
    if (!t->closure->captures.empty())
        arguments.append(at.address);
    for (Expression *item : e->items)
        arguments.append(evaluate(item));
    return call(b.symbol_address(crate.closure_symbol(t)), signature.parameters,
                signature.result, arguments.data(), into, nullptr);
}

/* f(a), of a type that has an impl of the Fn traits: core's own do.  The
   arguments are one tuple */
Value FunctionLowering::call_callable(Expression *e, Value into)
{
    Type *t = nullptr;
    Reached at = reach_through(e->left, e->peeled, t);
    const Trait *trait = program.call_shared_trait;
    if (e->calls_by == Use::Write)
        trait = program.call_mutable_trait;
    else if (e->calls_by == Use::Move)
        trait = program.call_trait;
    OwnedArray<Type *> elements;
    for (const Expression *item : e->items)
        elements.append(used_type(item));
    Type *tuple = types.tuple(unit.pool.list(elements));
    Value given;
    if (form_of(tuple) != Form::Nothing)
        given = slot_of(tuple);
    for (uint32_t i = 0; i < e->items.count; i++) {
        const FieldLayout &field = program.layout_of(tuple).variants[0][i];
        store(field.type, b.offset(given, static_cast<int64_t>(field.offset)),
              evaluate(e->items[i]));
    }
    std::array<Value, 2> arguments = {at.address, {}};
    if (t->is(Type::Kind::Object))
        arguments[0] = reference_to(at, {});
    if (e->calls_by == Use::Move)
        arguments[0] = load(t, at.address);
    if (given.id)
        arguments[1] = load(tuple, given);
    const std::array<Type *, 2> of = {t, tuple};
    Type *called =
        types.definition(trait->functions[0], unit.pool.list(of.data(), 2));
    if (!t->is(Type::Kind::Object))
        called = program.implementation_of(called);
    VCHECK(called);
    return call_function(called, arguments.data(), into);
}

/* the variables it captures, or where they are */
Value FunctionLowering::evaluate_closure(Expression *e, Value into)
{
    Type *t = e->type;
    crate.closure_symbol(t);
    if (form_of(t) == Form::Nothing)
        return {};
    if (!into.id)
        into = slot_of(t);
    const ClosureType &c = *t->closure;
    const Layout &layout = program.layout_of(t);
    for (uint32_t i = 0; i < c.captures.count; i++) {
        const Capture &capture = c.captures[i];
        Value at =
            b.offset(into, static_cast<int64_t>(layout.variants[0][i].offset));
        Value from = local_slot(capture.local);
        if (capture.is_reference)
            store_scalar(Scalar::Ptr, at, from);
        else
            store(capture.type, at, load(capture.type, from));
    }
    return into;
}

Value FunctionLowering::evaluate_call(Expression *e, Value into)
{
    if (e->variant)
        return evaluate_parts(e, into);
    if (!e->callee) {
        const Type *t = e->left->type;
        for (uint32_t i = 0; i < e->peeled; i++)
            t = t->element;
        if (t->is(Type::Kind::Closure))
            return call_closure(e, into);
        if (t->is(Type::Kind::Adt) || t->is(Type::Kind::Object))
            return call_callable(e, into);
    }
    OwnedArray<Value> arguments;
    if (!e->callee) {
        Value callee = evaluate(e->left);
        for (Expression *item : e->items)
            arguments.append(evaluate(item));
        Type *t = used_type(e->left);
        return call(callee, t->arguments, t->element, arguments.data(), into,
                    nullptr);
    }
    const Function &f = *e->callee->function;
    OwnedArray<Expression *> unnamed;
    for (uint32_t i = 0; i < e->items.count; i++) {
        if (i < f.parameters.count)
            arguments.append(evaluate(e->items[i]));
        else
            unnamed.append(e->items[i]);
    }
    if (!f.is_variadic)
        return call_function(e->callee, arguments.data(), into);
    SignatureTypes signature = program.lowered_signature(e->callee);
    return call(b.symbol_address(crate.function_symbol(e->callee)),
                signature.parameters, signature.result, arguments.data(), into,
                &unnamed);
}

Value FunctionLowering::evaluate_method_call(Expression *e, Value into)
{
    OwnedArray<Value> arguments;
    if (e->borrows && !e->peeled) {
        Value receiver = borrow(e->left, e->borrows_mutable, {});
        if (e->unsizes)
            receiver = make_fat(receiver,
                                size_constant(used_type(e->left)->length), {});
        arguments.append(receiver);
    } else {
        Type *t = nullptr;
        Reached at;
        if (e->borrows && !e->borrows_mutable)
            at = reach_shared(e->left, e->peeled, t);
        else
            at = reach_through(e->left, e->peeled, t);
        if (e->borrows) {
            if (!e->unsizes && !t->is_unsized())
                at.length = {};
            arguments.append(reference_to(at, {}));
        } else {
            if (program.needs_drop(t))
                unit.unsupported(e->left->at,
                                 "moving a value that has a destructor");
            Value v = load(t, at.address);
            if (form_of(t) == Form::Memory) {
                Value copied = slot_of(t);
                store(t, copied, v);
                v = copied;
            }
            arguments.append(v);
        }
    }
    for (Expression *item : e->items)
        arguments.append(evaluate(item));
    return call_function(e->callee, arguments.data(), into);
}

/* ---- intrinsics ---- */

/* the prelude's generic function of the name, for definition's result */
Value FunctionLowering::call_generic(const char *name, Type *definition,
                                     const Value *arguments, Value into)
{
    Function *f = program.prelude_function(name);
    Type *t = program.signature_of(definition).result;
    return call_function(types.definition(f, unit.pool.list(&t, 1)), arguments,
                         into);
}

/* whether x op y overflows, or (core's) what is left and whether */
Value FunctionLowering::overflowing(Binary op, Type *definition,
                                    const Value *arguments, Value into)
{
    Type *t = definition->arguments[0];
    Value overflows;
    Value v = integer_arithmetic(op, t, arguments[0], arguments[1], &overflows);
    Type *both = program.signature_of(definition).result;
    if (!both->is(Type::Kind::Tuple))
        return overflows;
    if (!into.id)
        into = slot_of(both);
    const List<FieldLayout> &fields = program.layout_of(both).variants[0];
    store(t, b.offset(into, static_cast<int64_t>(fields[0].offset)), v);
    store_scalar(Scalar::Bool,
                 b.offset(into, static_cast<int64_t>(fields[1].offset)),
                 overflows);
    return into;
}

Value FunctionLowering::swap_bytes(Type *t, Value x)
{
    if (t->is_wide())
        return make_wide({.low = b.bits(vir::Op::Bswap, wide_word(x, 1), 0),
                          .high = b.bits(vir::Op::Bswap, wide_word(x, 0), 0)});
    constexpr uint32_t word_bits = 64;
    const Scalar s = scalar_of(*t);
    Value swapped = b.bits(vir::Op::Bswap, b.convert(x, s, Scalar::U64), 0);
    return b.convert(
        combine(Binary::Shr, swapped, size_constant(word_bits - t->bits)),
        Scalar::U64, s);
}

Value FunctionLowering::intrinsic(Type *definition, const Value *arguments,
                                  Value into)
{
    Type *t = types.unit_type;
    if (!definition->arguments.empty())
        t = definition->arguments[0];
    const Layout &layout = program.layout_of(t);
    switch (definition->function->intrinsic) {
    case Intrinsic::WrappingAdd:
        return integer_arithmetic(Binary::Add, t, arguments[0], arguments[1],
                                  nullptr);
    case Intrinsic::WrappingSubtract:
        return integer_arithmetic(Binary::Sub, t, arguments[0], arguments[1],
                                  nullptr);
    case Intrinsic::WrappingMultiply:
        return integer_arithmetic(Binary::Mul, t, arguments[0], arguments[1],
                                  nullptr);
    case Intrinsic::AddOverflows:
        return overflowing(Binary::Add, definition, arguments, into);
    case Intrinsic::SubtractOverflows:
        return overflowing(Binary::Sub, definition, arguments, into);
    case Intrinsic::MultiplyOverflows:
        return overflowing(Binary::Mul, definition, arguments, into);
    case Intrinsic::Divide:
        return integer_arithmetic(Binary::Div, t, arguments[0], arguments[1],
                                  nullptr);
    case Intrinsic::Remainder:
        return integer_arithmetic(Binary::Rem, t, arguments[0], arguments[1],
                                  nullptr);
    case Intrinsic::ShiftLeft:
        return shift(Operator::ShiftLeft, t, arguments[0], arguments[1], t,
                     definition->function->at);
    case Intrinsic::ShiftRight:
        return shift(Operator::ShiftRight, t, arguments[0], arguments[1], t,
                     definition->function->at);
    case Intrinsic::Convert:
        return convert_number(arguments[0], t, definition->arguments[1]);
    case Intrinsic::SwapBytes:
        return swap_bytes(t, arguments[0]);
    case Intrinsic::RotateLeft:
        return call_generic("__rotate_left", definition, arguments, into);
    case Intrinsic::RotateRight:
        return call_generic("__rotate_right", definition, arguments, into);
    case Intrinsic::SaturatingAdd:
        return call_generic("__saturating_add", definition, arguments, into);
    case Intrinsic::SaturatingSubtract:
        return call_generic("__saturating_sub", definition, arguments, into);
    case Intrinsic::ReverseBits:
        return call_generic("__reverse_bits", definition, arguments, into);
    case Intrinsic::Lesser:
        return call_generic("__lesser", definition, arguments, into);
    case Intrinsic::Greater:
        return call_generic("__greater", definition, arguments, into);
    case Intrinsic::CountOnes:
    case Intrinsic::LeadingZeros:
    case Intrinsic::TrailingZeros:
        /* (core's are of the type counted in) */
        return convert_number(
            count_bits(definition->function->intrinsic, t, arguments[0]),
            types.u32, program.signature_of(definition).result);
    case Intrinsic::SquareRoot:
        return b.square_root(arguments[0]);
    case Intrinsic::SizeOf:
        return size_constant(layout.size);
    case Intrinsic::AlignOf:
        return size_constant(layout.align);
    case Intrinsic::Length:
        return open_fat(arguments[0]).length;
    case Intrinsic::Data:
        return open_fat(arguments[0]).address;
    case Intrinsic::MakeSlice:
        return make_fat(arguments[0], arguments[1], into);
    case Intrinsic::Transmute: {
        Type *to = definition->arguments[1];
        if (program.layout_of(to).size != layout.size) {
            unit.error(definition->function->at, "E0512",
                       "cannot transmute between types of different sizes");
            return anything(to, into);
        }
        return load(to, spill(t, arguments[0]));
    }
    case Intrinsic::Offset: {
        Value bytes = b.binary(Binary::Mul, arguments[1],
                               size_constant(layout.size), false, false);
        return b.offset(arguments[0], bytes);
    }
    case Intrinsic::EqualParts:
        return equal_parts(t, arguments[0], arguments[1]);
    case Intrinsic::CompareParts:
        return order_parts(*program.compare_trait, definition->arguments[1], t,
                           arguments, into);
    case Intrinsic::OrderParts:
        return order_parts(*program.order_trait, definition->arguments[1], t,
                           arguments, into);
    case Intrinsic::CloneParts:
        if (!into.id)
            into = slot_of(t);
        clone_parts(t, arguments[0], into);
        return load(t, into);
    case Intrinsic::FormatParts:
        return format_parts(t, arguments[0], arguments[1]);
    case Intrinsic::SizeOfValue:
    case Intrinsic::AlignOfValue: {
        const bool wants_size =
            definition->function->intrinsic == Intrinsic::SizeOfValue;
        if (t->is(Type::Kind::Slice)) {
            const Layout &element = program.layout_of(t->element);
            if (!wants_size)
                return size_constant(element.align);
            return b.binary(Binary::Mul, open_fat(arguments[0]).length,
                            size_constant(element.size), false, false);
        }
        if (t->is(Type::Kind::Object))
            return table_part(Scalar::U64, arguments[0],
                              2 - static_cast<uint32_t>(wants_size));
        if (t->is(Type::Kind::Str) && wants_size)
            return open_fat(arguments[0]).length;
        if (wants_size)
            return size_constant(layout.size);
        return size_constant(std::max(layout.align, 1u));
    }
    case Intrinsic::DropInPlace:
        drop_at(t, arguments[0], definition->function->at);
        return {};
    case Intrinsic::NeedsDrop:
        return b.integer(vir::Type::I32,
                         static_cast<int64_t>(program.needs_drop(t)));
    case Intrinsic::Distance:
        return b.binary(Binary::Div, b.difference(arguments[0], arguments[1]),
                        size_constant(std::max<uint64_t>(layout.size, 1)), true,
                        false);
    case Intrinsic::PointersEqual:
        return b.compare(Compare::Eq, arguments[0], arguments[1], false);
    case Intrinsic::PointersDiffer:
        return b.compare(Compare::Ne, arguments[0], arguments[1], false);
    case Intrinsic::Move:
    case Intrinsic::Fill: {
        const char *name = "memmove";
        std::array<Value, 3> pieces = {arguments[1], arguments[0], {}};
        Scalar second = Scalar::Ptr;
        if (definition->function->intrinsic == Intrinsic::Fill) {
            name = "memset";
            second = Scalar::I32;
            pieces = {
                arguments[0],
                b.to_piece(b.convert(arguments[1], Scalar::U8, Scalar::I32),
                           Scalar::I32),
                {}};
        }
        pieces[2] = b.binary(Binary::Mul, arguments[2],
                             size_constant(layout.size), false, false);
        Signature signature;
        signature.result(Scalar::Ptr);
        signature.parameter(Scalar::Ptr);
        signature.parameter(second);
        signature.parameter(Scalar::U64);
        if (crate.object.is_windows())
            signature.microsoft();
        b.call(b.symbol_address(crate.c_function(name)), signature,
               pieces.data(), 3, Scalar::Ptr, true);
        return {};
    }
    case Intrinsic::Load:
        return load(t, arguments[0]);
    case Intrinsic::Store:
        store(t, arguments[0], arguments[1]);
        return {};
    case Intrinsic::FirstOne: {
        if (t->is_wide())
            return convert_number(
                count_bits(Intrinsic::TrailingZeros, t, arguments[0]),
                types.u32, t);
        Scalar s = scalar_of(*t);
        return b.convert(b.bits(vir::Op::Ctz,
                                b.convert(arguments[0], s, Scalar::U64),
                                vir::VirInsnFlagNz),
                         Scalar::U64, s);
    }
    case Intrinsic::Same:
        return arguments[0];
    case Intrinsic::Trap:
        b.trap();
        return {};
    case Intrinsic::Discriminant:
        return discriminant(t, arguments[0]);
    case Intrinsic::Nothing:
    case Intrinsic::None:
        break;
    }
    return {};
}

/* ---- derives ---- */

/* the fields of the values at x and y, one after the other, until two
   differ */
Value FunctionLowering::equal_parts(Type *t, Value x, Value y)
{
    Value made = b.slot(1, 1);
    Label differs = b.label(), end = b.label();
    store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 0));
    if (t->is(Type::Kind::Array)) {
        std::array<Value, 2> slices = {
            make_fat(x, size_constant(t->length), {}),
            make_fat(y, size_constant(t->length), {})};
        Type *slice = types.slice(t->element);
        return call_function(program.method_of(*program.equal_trait, 0, slice),
                             slices.data(), {});
    }
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum) {
        if (!layout.size)
            return b.integer(vir::Type::I32, 1);
        tag = load_tag(t, x);
        test(b.compare(Compare::Eq, tag, load_tag(t, y), false), differs);
    }
    Label equal = b.label();
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        if (tag.id && fields.empty())
            continue;
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        for (const FieldLayout &field : fields) {
            auto offset = static_cast<int64_t>(field.offset);
            test(equals(field.type, load(field.type, b.offset(x, offset)),
                        load(field.type, b.offset(y, offset))),
                 differs);
        }
        b.branch(equal);
        b.place(next);
    }
    b.place(equal);
    store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 1));
    b.branch(end);
    b.place(differs);
    b.place(end);
    return load_scalar(Scalar::Bool, made);
}

/* partial_cmp or cmp, whose result is a `made`: the first field's that is not
   arguments[3], Equal.  arguments[2] is the variants' */
Value FunctionLowering::order_parts(const Trait &trait, Type *made, Type *t,
                                    const Value *arguments, Value into)
{
    const Value x = arguments[0], y = arguments[1];
    if (t->is(Type::Kind::Array)) {
        std::array<Value, 2> slices = {
            make_fat(x, size_constant(t->length), {}),
            make_fat(y, size_constant(t->length), {})};
        return call_function(
            program.method_of(trait, 0, types.slice(t->element)), slices.data(),
            into);
    }
    Value found = slot_of(made);
    store(made, found, arguments[2]);
    const Value equal = arguments[3];
    Label end = b.label();
    test(equals(made, load(made, found), equal), end);
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && layout.size)
        tag = load_tag(t, x);
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        if (tag.id && fields.empty())
            continue;
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        for (const FieldLayout &field : fields) {
            auto offset = static_cast<int64_t>(field.offset);
            std::array<Value, 2> parts = {b.offset(x, offset),
                                          b.offset(y, offset)};
            store(made, found,
                  call_function(program.method_of(trait, 0, field.type),
                                parts.data(), {}));
            test(equals(made, load(made, found), equal), end);
        }
        b.branch(end);
        b.place(next);
    }
    b.branch(end);
    b.place(end);
    return load(made, found);
}

/* the value at from cloned to into, field by field */
void FunctionLowering::clone_parts(Type *t, Value from, Value into)
{
    store(t, into, load(t, from));
    if (program.is_copy(t))
        return;
    Function *clone = program.clone_trait->functions[0];
    if (t->is(Type::Kind::Array)) {
        uint64_t stride = program.layout_of(t->element).size;
        for (uint64_t i = 0; i < t->length; i++) {
            auto offset = static_cast<int64_t>(i * stride);
            Value x = b.offset(from, offset), to = b.offset(into, offset);
            store(t->element, to,
                  call_function(types.definition(
                                    clone, {.items = &t->element, .count = 1}),
                                &x, to));
        }
        return;
    }
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && layout.size)
        tag = load_tag(t, from);
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        for (const FieldLayout &field : layout.variants[n]) {
            if (program.is_copy(field.type))
                continue;
            auto offset = static_cast<int64_t>(field.offset);
            Value x = b.offset(from, offset), to = b.offset(into, offset);
            Type *of = field.type;
            store(of, to,
                  call_function(
                      types.definition(clone, {.items = &of, .count = 1}), &x,
                      to));
        }
        b.place(next);
    }
}

void FunctionLowering::write_text(Value formatter, const char *s)
{
    std::array<Value, 2> arguments = {formatter, text(s)};
    call_prelude("__write", arguments.data());
}

void FunctionLowering::write_name(Value formatter, Name name)
{
    OwnedArray<uint8_t> bytes;
    for (int i = 0; i < unit.length_of(name); i++)
        bytes.append(static_cast<uint8_t>(unit.text_of(name)[i]));
    std::array<Value, 2> arguments = {
        formatter, text({.items = bytes.data(), .count = bytes.size()})};
    call_prelude("__write", arguments.data());
}

void FunctionLowering::format_value(Function *f, Type *t, Value address,
                                    Value formatter, Label failed)
{
    std::array<Value, 2> arguments = {address, formatter};
    Type *definition = types.definition(f, {.items = &t, .count = 1});
    Value made = call_function(definition, arguments.data(), {});
    /* enum Result { Ok(T), Err(E) } */
    Label good = b.label();
    b.branch_if(load_tag(program.signature_of(definition).result, made), failed,
                good);
    b.place(good);
}

void FunctionLowering::format_field(Type *t, Value address, Value formatter,
                                    Label failed)
{
    format_value(program.debug_trait->functions[0], t, address, formatter,
                 failed);
}

/* Name, Name(a, b), Name { x: a, y: b }, (a, b) */
Value FunctionLowering::format_parts(Type *t, Value x, Value formatter)
{
    Value made = slot_of(types.boolean);
    store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 0));
    Label end = b.label(), failed = b.label();
    if (t->is(Type::Kind::Array)) {
        format_field(types.slice(t->element),
                     make_fat(x, size_constant(t->length), {}), formatter,
                     failed);
        store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 1));
        b.branch(failed);
        b.place(failed);
        return load_scalar(Scalar::Bool, made);
    }
    const Layout &layout = program.layout_of(t);
    bool is_tuple = t->is(Type::Kind::Tuple);
    Value tag;
    if (!is_tuple && t->adt->is_enum && layout.size)
        tag = load_tag(t, x);
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        const Variant *v = nullptr;
        if (!is_tuple)
            v = &t->adt->variants[n];
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag, b.integer(tag.type, v->value),
                           false),
                 next);
        if (v)
            write_name(formatter, v->name);
        bool is_named = v && v->shape == Variant::Shape::Named;
        bool has_parentheses = is_tuple || v->shape == Variant::Shape::Tuple;
        if (has_parentheses)
            write_text(formatter, "(");
        else if (is_named && !fields.empty())
            write_text(formatter, " { ");
        for (uint32_t i = 0; i < fields.count; i++) {
            if (i)
                write_text(formatter, ", ");
            if (is_named) {
                write_name(formatter, v->fields[i].name);
                write_text(formatter, ": ");
            }
            format_field(fields[i].type,
                         b.offset(x, static_cast<int64_t>(fields[i].offset)),
                         formatter, failed);
        }
        if (is_tuple && fields.count == 1)
            write_text(formatter, ",");
        if (has_parentheses)
            write_text(formatter, ")");
        else if (is_named && !fields.empty())
            write_text(formatter, " }");
        b.branch(end);
        b.place(next);
    }
    b.place(end);
    store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 1));
    b.branch(failed);
    b.place(failed);
    return load_scalar(Scalar::Bool, made);
}

/* ---- macros ---- */

/* the flags __Formatter::options has, as the prelude's names */
namespace format_flag
{
constexpr uint32_t Left = 1, Center = 2, Right = 3, Plus = 4, Alternate = 8,
                   Zero = 16;
constexpr uint32_t BaseShift = 8;
} // namespace format_flag

static uint32_t flags_of(const FormatPiece &piece)
{
    uint32_t flags = static_cast<uint32_t>(piece.base)
                     << format_flag::BaseShift;
    if (piece.align == '<')
        flags |= format_flag::Left;
    else if (piece.align == '^')
        flags |= format_flag::Center;
    else if (piece.align == '>')
        flags |= format_flag::Right;
    if (piece.plus)
        flags |= format_flag::Plus;
    if (piece.alternate)
        flags |= format_flag::Alternate;
    if (piece.zero)
        flags |= format_flag::Zero;
    return flags;
}

/* arguments: a reference to each of e's items; goes to failed at the first
   that returns Err */
void FunctionLowering::format_pieces(const Expression *e,
                                     const OwnedArray<Value> &arguments,
                                     Value formatter, Label failed)
{
    for (const FormatPiece &piece : e->format) {
        if (!piece.is_argument) {
            if (piece.text.empty())
                continue;
            std::array<Value, 2> written = {formatter, text(piece.text)};
            call_prelude("__write", written.data());
            continue;
        }
        std::array<Value, 5> options = {
            formatter,
            b.integer(vir::Type::I32, static_cast<unsigned char>(piece.fill)),
            b.integer(vir::Type::I32, flags_of(piece)),
            size_constant(piece.width),
            b.integer(vir::Type::I32, piece.precision)};
        call_prelude("__set_options", options.data());
        Type *t = used_type(e->items[piece.argument]);
        Function *fmt = program.display_trait->functions[0];
        if (piece.debug)
            fmt = program.debug_trait->functions[0];
        format_value(fmt, t, arguments[piece.argument], formatter, failed);
    }
}

void FunctionLowering::assertion(Expression *e)
{
    Label good = b.label(), bad = b.label(), failed = b.label();
    Value left, right;
    Type *t = nullptr;
    if (e->macro == Macro::Assert) {
        condition(e->left, good, bad);
    } else {
        t = used_type(e->left);
        left = borrow(e->left, false, {});
        right = borrow(e->right, false, {});
        Value equal = equals(types.reference(t, false), left, right);
        if (e->macro == Macro::AssertEqual)
            b.branch_if(equal, good, bad);
        else
            b.branch_if(equal, bad, good);
    }
    b.place(bad);
    OwnedArray<Value> arguments;
    for (Expression *item : e->items)
        arguments.append(borrow(item, false, {}));
    Value where = place_text(e->at);
    Value formatter = call_prelude("__open_panic", &where);
    if (e->macro != Macro::Assert) {
        if (e->macro == Macro::AssertEqual)
            write_text(formatter, "assertion `left == right` failed");
        else
            write_text(formatter, "assertion `left != right` failed");
        if (!e->format.empty())
            write_text(formatter, ": ");
    }
    format_pieces(e, arguments, formatter, failed);
    if (e->macro != Macro::Assert) {
        write_text(formatter, "\n  left: ");
        format_field(t, left, formatter, failed);
        write_text(formatter, "\n right: ");
        format_field(t, right, formatter, failed);
    }
    b.branch(failed);
    b.place(failed);
    call_prelude("__close_panic", nullptr);
    b.place(good);
}

Value FunctionLowering::evaluate_macro(Expression *e, Value into)
{
    if (e->macro == Macro::Assert || e->macro == Macro::AssertEqual ||
        e->macro == Macro::AssertNotEqual) {
        assertion(e);
        return {};
    }
    Value written;
    if (e->macro == Macro::Write || e->macro == Macro::WriteLine) {
        Type *t = nullptr;
        written = reach_through(e->left, e->peeled, t).address;
    }
    OwnedArray<Value> arguments;
    for (Expression *item : e->items)
        arguments.append(borrow(item, false, {}));
    if (b.is_terminated())
        return anything(e->type, into);
    Value formatter;
    Label failed = b.label(), end = b.label();
    switch (e->macro) {
    case Macro::Panic: {
        Value where = place_text(e->at);
        formatter = call_prelude("__open_panic", &where);
        format_pieces(e, arguments, formatter, failed);
        b.branch(failed);
        b.place(failed);
        return call_prelude("__close_panic", nullptr);
    }
    case Macro::Write:
    case Macro::WriteLine:
        /* (the options are this call's own, on the same stream) */
        formatter = call_prelude("__reopen", &written);
        break;
    default: {
        int64_t stream = 1;
        if (e->macro == Macro::ErrorPrint || e->macro == Macro::ErrorPrintLine)
            stream = 2;
        Value number = b.integer(vir::Type::I32, stream);
        formatter = call_prelude("__open", &number);
        break;
    }
    }
    format_pieces(e, arguments, formatter, failed);
    if (e->macro == Macro::PrintLine || e->macro == Macro::ErrorPrintLine ||
        e->macro == Macro::WriteLine)
        write_text(formatter, "\n");
    if (!written.id) {
        b.branch(end);
        b.place(failed);
        Value where = place_text(e->at);
        call_prelude("__print_failed", &where);
        b.place(end);
        return {};
    }
    if (!into.id)
        into = slot_of(e->type);
    call_prelude("__written", nullptr, into);
    b.branch(end);
    b.place(failed);
    call_prelude("__not_written", nullptr, into);
    b.place(end);
    return into;
}

} // namespace rust
