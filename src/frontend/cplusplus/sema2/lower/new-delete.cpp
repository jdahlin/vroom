/*
 * new-delete.cpp: [expr.new], [expr.delete] and [expr.prim.id.dtor] in VIR,
 * and the deleting destructors [expr.delete]/3 calls through the virtual
 * table ([abi:array-cookies]: where an array's count is kept).  Ported from
 * vir-build/new-delete.cpp.
 */
#include "../context/exception-specification.h"
#include "../context/usual-deallocation.h"
#include "../model/class.h"
#include "lowering.h"

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Label;
using codegen::gen::Passing;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

static Place word_at(Value address)
{
    return {.address = address, .scalar = Scalar::I64, .align = 8};
}

static Place pointer_at(Value address)
{
    return {.address = address, .scalar = Scalar::Ptr, .align = 8};
}

static Value word(uint64_t value, FunctionBuilder &b)
{
    return b.integer(vir::Type::I64, static_cast<int64_t>(value));
}

static Value is_null(Value pointer, FunctionBuilder &b)
{
    return b.compare(Compare::Eq, pointer, b.integer(vir::Type::Ptr, 0), false);
}

/* an array type's innermost element and how many of them it has */
struct Elements {
    Type of;
    uint64_t count = 1;
};

static Elements elements_of(Type type)
{
    Elements elements{.of = type};
    while (auto array = elements.of.as_array()) {
        elements.count *= array->bound();
        elements.of = array->element();
    }
    return elements;
}

/* [abi:array-cookies]: the bytes before the elements: the count, and room
   to align them; Apple's arm64: the element's size, then the count */
uint64_t Lowering::cookie_bytes(Type element) const
{
    uint64_t least = 8;
    if (back_end.target() == vir::Target::A64Darwin)
        least = 16;
    return std::max<uint64_t>(least, context.layout(element)->alignment);
}

Value Lowering::cookie_count(Value elements, FunctionBuilder &b)
{
    return b.offset(elements, int64_t{-8});
}

Value Lowering::call_with(Function f, const OwnedArray<Value> &given,
                          FunctionBuilder &b)
{
    OwnedArray<Type> types;
    for (Parameter parameter : f.parameters())
        types.append(parameter.type);
    AbiSignature abi;
    abi_signature(f.return_type(), types, false, false, abi);
    if (!abi.result_passed || !abi.parameters_passed || abi.result.aggregate ||
        f.parameters().variadic() || given.size() != types.size()) {
        refuse(f.where(), "abi:calls",
               "an allocation or deallocation function of this signature");
        return b.integer(vir::Type::Ptr, 0);
    }
    OwnedArray<Value> pieces;
    for (uint32_t i = 0; i < given.size(); i++) {
        const Passed &passed = abi.parameters[i];
        if (!passed.aggregate) {
            pieces.append(b.to_piece(given[i], passed.scalar));
            continue;
        }
        if (passed.passing.kind != Passing::Kind::Registers) {
            pieces.append(given[i]);
            continue;
        }
        std::array<Value, 4> loaded{};
        b.load_pieces(passed.passing, given[i],
                      context.layout(types[i])->alignment, loaded.data());
        for (uint32_t k = 0; k < passed.passing.pieces; k++)
            pieces.append(loaded[k]);
    }
    Value callee = b.symbol_address(function_symbol(f).reference());
    Scalar result = Scalar::I32;
    if (abi.has_result)
        result = abi.result.scalar;
    before_call(!non_throwing(f), b);
    Value made = b.call(callee, abi.signature, pieces.data(), pieces.size(),
                        result, abi.has_result);
    b.unwind_to({});
    if (!abi.has_result)
        return made;
    return b.from_piece(made, result);
}

/* [expr.delete]/10, [expr.new]/28: the arguments a deallocation function
   takes: the storage, then a usual one's tag, size and alignment, or the
   placement's */
void Lowering::deallocate(const Deallocation &d, FunctionBuilder &b)
{
    OwnedArray<Value> given;
    given.append(d.storage);
    if (d.placement) {
        for (uint32_t i = 0; i < d.count; i++)
            given.append(deallocation_arguments[d.first + i]);
        (void)call_with(d.function, given, b);
        return;
    }
    AllocationTypes types = allocation_types(context);
    auto usual = usual_parameters(d.function, types);
    if (!usual || (usual->sized && !d.size)) {
        refuse(d.function.where(), "expr.delete",
               "the arguments of this deallocation function");
        return;
    }
    if (usual->destroying)
        given.append(temporary(*types.destroying, b));
    if (usual->sized)
        given.append(*d.size);
    if (usual->aligned)
        given.append(word(d.alignment, b));
    (void)call_with(d.function, given, b);
}

/* [expr.new]/19: the size, the alignment where the function takes it, and
   the new-placement's arguments; `first`, `count`: the last ones kept in
   deallocation_arguments */
Value Lowering::allocate(Expression e, Value size, uint64_t alignment,
                         bool keep, FunctionBuilder &b)
{
    Function f = e.allocation_function();
    uint32_t placement = e.new_form().placement;
    ParameterList parameters = f.parameters();
    if (parameters.variadic() || parameters.size() < placement + 1) {
        refuse(e.where(), "expr.new", "a variadic allocation function");
        return b.integer(vir::Type::Ptr, 0);
    }
    OwnedArray<Type> types;
    for (Parameter parameter : parameters)
        types.append(parameter.type);
    OwnedArray<Value> given;
    given.append(size);
    if (parameters.size() == placement + 2)
        given.append(word(alignment, b));
    uint32_t start = e.placement_start();
    for (uint32_t i = 0; i < placement; i++) {
        Expression argument = e.operand(start + i);
        Type type = types[given.size()];
        Value value;
        if (type.as_class()) {
            value = temporary(type, b);
            initialize_object(argument, value, b);
        } else {
            value = initial_value(type, argument, b);
        }
        given.append(value);
        if (keep)
            deallocation_arguments.append(value);
    }
    return call_with(f, given, b);
}

/* [expr.new]/16: the elements' bytes and the cookie's, all ones when they
   do not fit: no allocation function has that many ([expr.new]/9) */
Value Lowering::array_bytes(Value count, uint64_t element, uint64_t cookie,
                            FunctionBuilder &b)
{
    if (element == 1 && !cookie)
        return count;
    Place size = word_at(b.slot(8, 8));
    b.store(size, word(UINT64_MAX, b));
    Label fits = b.label();
    Label done_ = b.label();
    b.branch_if(b.compare(Compare::Gt, count,
                          word((UINT64_MAX - cookie) / element, b), false),
                done_, fits);
    b.place(fits);
    Value bytes = b.binary(Binary::Mul, count, word(element, b), false, false);
    b.store(size, b.binary(Binary::Add, bytes, word(cookie, b), false, false));
    b.branch(done_);
    b.place(done_);
    return b.load(size);
}

/* [expr.new]/22: the `count` elements of type `element` from `first` on,
   each initialized; those made are destroyed if a later one's
   initialization throws ([except.ctor]/3) */
void Lowering::initialize_new_array(Expression e, Value first, Value count,
                                    Type element, FunctionBuilder &b)
{
    auto initializer = e.object_initializer();
    auto c = element.as_class();
    if (!initializer && (!c || c->has_trivial_default_constructor()))
        return;
    uint64_t size = context.layout(element)->size;
    auto scalar = scalar_of(element);
    if (!c && !scalar) {
        refuse(e.where(), "expr.new", "a new array's elements of this type");
        return;
    }
    Value bytes = b.binary(Binary::Mul, count, word(size, b), false, false);
    Value end = b.offset(first, bytes);
    Value cursor = b.slot(8, 8);
    b.store(pointer_at(cursor), first);
    uint32_t mark = live.size();
    if (c && c->has_nontrivial_destructor()) {
        LiveObject made{.of = c,
                        .at = first,
                        .kind = LiveObject::Kind::Elements,
                        .unwinding_only = true};
        made.extent = cursor;
        live.append(made);
    }
    Label test = b.label();
    Label body = b.label();
    Label done_ = b.label();
    b.branch(test);
    b.place(test);
    Value current = b.load(pointer_at(cursor));
    b.branch_if(b.compare(Compare::Ne, current, end, false), body, done_);
    b.place(body);
    uint32_t inner = live.size();
    if (!c)
        b.store({.address = current,
                 .scalar = *scalar,
                 .align = codegen::gen::scalar_size(*scalar)},
                initial_value(element, *initializer, b));
    else if (initializer)
        initialize_object(*initializer, current, b);
    else
        default_initialize(*c, current, b);
    end_full_expression(inner, b);
    b.store(pointer_at(cursor), b.offset(current, static_cast<int64_t>(size)));
    b.branch(test);
    b.place(done_);
    live.resize(mark);
}

/* [expr.new]: the storage, the object made in it, its address */
Value Lowering::new_expression(Expression e, FunctionBuilder &b)
{
    NewForm form = e.new_form();
    Type allocated = e.type().as_pointer()->pointee();
    Elements elements = elements_of(allocated);
    ObjectLayout layout = *context.layout(elements.of);
    uint64_t cookie = 0;
    if (form.cookie)
        cookie = cookie_bytes(elements.of);
    Optional<Value> count;
    Value size = word(context.layout(allocated)->size, b);
    if (auto bound = e.element_count()) {
        count = expression(*bound, b);
        size = array_bytes(*count, context.layout(allocated)->size, cookie, b);
        if (elements.count != 1)
            count = b.binary(Binary::Mul, *count, word(elements.count, b),
                             false, false);
    } else if (allocated.as_array()) {
        count = word(elements.count, b);
    }
    bool freed = form.deallocated && back_end.exceptions();
    bool usual = false;
    if (freed)
        if (auto parameters = usual_parameters(e.deallocation_function(),
                                               allocation_types(context)))
            usual = form.placement == 0;
    uint32_t kept = deallocation_arguments.size();
    Value storage;
    if (form.reserved)
        storage = expression(e.operand(e.placement_start()), b);
    else
        storage = allocate(e, size, layout.alignment, freed && !usual, b);
    if (failed)
        return storage;
    Place result = pointer_at(b.slot(8, 8));
    b.store(result, storage);
    /* [expr.new]/23: a null result of a non-throwing allocation function
       is the new-expression's */
    Label done_ = b.label();
    Value null;
    if (form.may_be_null) {
        Label made = b.label();
        null = is_null(storage, b);
        b.branch_if(null, done_, made);
        b.place(made);
    }
    uint32_t mark = live.size();
    if (freed) {
        deallocations.append({.function = e.deallocation_function(),
                              .storage = storage,
                              .size = size,
                              .alignment = layout.alignment,
                              .placement = !usual,
                              .first = kept,
                              .count = deallocation_arguments.size() - kept});
        LiveObject entry{.of = none_value,
                         .at = storage,
                         .kind = LiveObject::Kind::Storage,
                         .unwinding_only = true};
        entry.action = deallocations.size() - 1;
        live.append(entry);
    }
    Value first = storage;
    if (cookie) {
        first = b.offset(storage, static_cast<int64_t>(cookie));
        if (back_end.target() == vir::Target::A64Darwin)
            b.store(word_at(b.offset(first, int64_t{-16})),
                    word(layout.size, b));
        b.store(word_at(cookie_count(first, b)), *count);
        b.store(result, first);
    }
    auto initializer = e.object_initializer();
    auto c = allocated.as_class();
    if (count) {
        initialize_new_array(e, first, *count, elements.of, b);
    } else if (c) {
        if (initializer)
            initialize_object(*initializer, first, b);
        else
            default_initialize(*c, first, b);
    } else if (initializer) {
        auto scalar = scalar_of(allocated);
        if (scalar)
            b.store({.address = first,
                     .scalar = *scalar,
                     .align = codegen::gen::scalar_size(*scalar),
                     .is_volatile = allocated.is_volatile()},
                    initial_value(allocated, *initializer, b));
        else
            refuse(e.where(), "expr.new", "an object of this type");
    }
    if (freed)
        retire(mark);
    if (form.may_be_null)
        conditional_since(mark, null, false, b);
    if (!b.is_terminated())
        b.branch(done_);
    b.place(done_);
    return b.load(result);
}

/* the place of class `c`'s destructors in its virtual table: its own
   destructor's, or of an implicit one the overridden one's of a base that
   shares its table (none: not known here) */
Optional<uint32_t> Lowering::destructor_slot(Class c) const
{
    if (auto declared = c.destructor())
        return declared->vtable_slot();
    for (BaseClass base : c.bases())
        if (!base.offset && virtual_destructor(base.base))
            return destructor_slot(base.base);
    return none_value;
}

/* [class.virtual]/16: the final overrider of class `c`'s destructor
   called, the complete object one or the `deleting` one after it
   ([abi:vtable-components]) */
void Lowering::destroy_virtually(Class c, bool deleting, Value at,
                                 FunctionBuilder &b)
{
    auto slot = destructor_slot(c);
    if (!slot) {
        refuse(c.where(), "class.dtor",
               "a virtual destructor of a base class with its own table");
        return;
    }
    uint32_t place = *slot + static_cast<uint32_t>(deleting);
    Value entry = b.offset(b.load(pointer_at(at)), int64_t{8} * place);
    call_destructor(b.load(pointer_at(entry)), at, destruction_throws(c), b);
}

void Lowering::call_destructor(Value callee, Value at, bool may_throw,
                               FunctionBuilder &b)
{
    AbiSignature abi;
    abi_signature(Type::fundamental(FundamentalType::Void), {}, false, true,
                  abi);
    Value object = b.to_piece(at, Scalar::Ptr);
    before_call(may_throw, b);
    (void)b.call(callee, abi.signature, &object, 1, Scalar::I32, false);
    b.unwind_to({});
}

/* [expr.delete]/7: the deallocation function is called "regardless of
   whether the destructor for the object or some element of the array
   throws an exception" */
uint32_t Lowering::guard_storage(const Deallocation &d)
{
    deallocations.append(d);
    LiveObject entry{.of = none_value,
                     .at = d.storage,
                     .kind = LiveObject::Kind::Storage,
                     .unwinding_only = true};
    entry.action = deallocations.size() - 1;
    live.append(entry);
    return live.size() - 1;
}

/* [expr.delete]: nothing for a null pointer (/7); else the object's
   destructor or the elements', the last first (/6), then the deallocation
   function */
void Lowering::delete_expression(Expression e, FunctionBuilder &b)
{
    DeleteForm form = e.delete_form();
    Value object = expression(e.operand(), b);
    Elements elements = elements_of(e.operand().type().as_pointer()->pointee());
    auto c = elements.of.as_class();
    auto complete = context.layout(elements.of);
    if (!complete) {
        refuse(e.where(), "expr.delete", "deleting an incomplete object");
        return;
    }
    ObjectLayout layout = *complete;
    Label work = b.label();
    Label done_ = b.label();
    b.branch_if(is_null(object, b), done_, work);
    b.place(work);
    uint32_t mark = live.size();
    if (form.virtual_ && !form.global) {
        /* /3: the deleting destructor frees it too */
        destroy_virtually(*c, true, object, b);
        b.branch(done_);
        b.place(done_);
        return;
    }
    Deallocation freed{.function = e.deallocation_function(),
                       .storage = object,
                       .size = word(layout.size, b),
                       .alignment = layout.alignment};
    if (form.destroying) {
        deallocate(freed, b);
    } else if (form.virtual_) {
        /* /11: the global function, on the most derived object: its place
           is read before the destructor changes the table */
        Value table = b.load(pointer_at(object));
        Value top = b.load(word_at(b.offset(table, int64_t{-16})));
        freed.storage = b.offset(object, top);
        guard_storage(freed);
        destroy_virtually(*c, false, object, b);
        live.resize(mark);
        deallocate(freed, b);
    } else if (form.array) {
        freed.size = none_value;
        if (form.cookie) {
            uint64_t cookie = cookie_bytes(elements.of);
            freed.storage = b.offset(object, -static_cast<int64_t>(cookie));
            Value count = b.load(word_at(cookie_count(object, b)));
            Value bytes = b.binary(Binary::Mul, count, word(layout.size, b),
                                   false, false);
            freed.size =
                b.binary(Binary::Add, bytes, word(cookie, b), false, false);
            if (c && c->has_nontrivial_destructor()) {
                guard_storage(freed);
                Value extent = b.slot(8, 8);
                b.store(pointer_at(extent), b.offset(object, bytes));
                destroy_elements(*c, object, extent, b);
                live.resize(mark);
            }
        }
        deallocate(freed, b);
    } else {
        if (c && c->has_nontrivial_destructor()) {
            guard_storage(freed);
            destroy(*c, object, b);
            live.resize(mark);
        }
        deallocate(freed, b);
    }
    b.branch(done_);
    b.place(done_);
}

/* [class.dtor]/16, [expr.prim.id.dtor]/2: a pseudo-destructor only
   evaluates its object expression */
void Lowering::destructor_call(Expression e, FunctionBuilder &b)
{
    auto c = e.destroyed_type().as_class();
    if (!c || !c->has_nontrivial_destructor()) {
        discarded(e.operand(), b);
        return;
    }
    Value object = address(e.operand(), b);
    if (e.destroys_virtually())
        destroy_virtually(*c, false, object, b);
    else
        destroy(*c, object, b);
}

/* [class.dtor]/16: "the non-array deallocation function is determined as if
   for the expression delete this appearing in a non-virtual destructor of
   the destructor's class"; a destroying one destroys the object itself */
void Lowering::deleting_body(const DeletingBody &body)
{
    AbiSignature abi;
    abi_signature(Type::fundamental(FundamentalType::Void), {}, false, true,
                  abi);
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), body.symbol.reference(),
                      abi.signature, back_end.windows());
    begin_function(!destruction_throws(body.of));
    Value object = b.parameter(0, Scalar::Ptr);
    ObjectLayout layout = *context.layout(Type::of_class(body.of));
    AllocationTypes types = allocation_types(context);
    auto function = usual_deallocation(
        class_deallocation_functions(context, body.of,
                                     Name::allocation(true, false)),
        types,
        {.sized = true, .aligned = layout.alignment > 16, .destroying = true});
    if (function && !function->body() && function->instantiated_from()) {
        refuse(function->where(), "class.dtor",
               "a member of a class template that a virtual destructor uses");
        return;
    }
    if (function) {
        Deallocation freed{.function = *function,
                           .storage = object,
                           .size = word(layout.size, b),
                           .alignment = layout.alignment};
        if (!usual_parameters(*function, types)->destroying) {
            guard_storage(freed);
            call_constructor(base_destructor(body.of), object, b,
                             destruction_throws(body.of));
            live.resize(0);
        }
        deallocate(freed, b);
    } else {
        /* (the global one: with the size, and an over-aligned class's
           alignment) */
        std::array<Value, 3> given = {object, word(layout.size, b),
                                      word(layout.alignment, b)};
        const char *name = "_ZdlPvm";
        uint32_t count = 2;
        if (layout.alignment > 16) {
            name = "_ZdlPvmSt11align_val_t";
            count = 3;
        }
        if (destruction_throws(body.of) && back_end.exceptions())
            refuse(body.of.where(), "expr.delete",
                   "a deleting destructor of a destructor that may throw");
        call_constructor(base_destructor(body.of), object, b, false);
        runtime_call(name, {given.data(), count}, none_value, false, b);
    }
    if (failed)
        return;
    b.return_void();
    finish_unwinding(b);
    if (failed)
        return;
    if (!b.finish()) {
        context.not_yet(body.of.where(), "implimits",
                        "a function past a VIR limit");
        return;
    }
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    back_end.function_body(body.symbol, built, named);
}

} // namespace cplusplus::sema2
