/*
 * new-delete.cpp: [expr.new], [expr.delete] and [expr.prim.id.dtor] in VIR,
 * and the deleting destructors [expr.delete]/3 calls through the virtual
 * table ([abi:array-cookies]: where an array's count is kept).  Ported from
 * vir-build/new-delete.cpp.
 */
module;

#include <ranges>
#include <algorithm>
#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :model;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Passing;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

static Place word_at(Value address)
{
    return {.address = address, .scalar = Scalar::I64, .align = 8};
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
   to align them; Apple's arm64: the element's size, then the count, then
   the room; Microsoft's: the count, then the room */
uint64_t Lowering::cookie_bytes(Type element) const
{
    uint64_t least = word_bytes();
    if (back_end.target() == vir::Target::A64Darwin)
        least = 16;
    return std::max<uint64_t>(least, context.layout(element)->alignment);
}

Value Lowering::cookie_count(Value elements, uint64_t cookie,
                             FunctionBuilder &b)
{
    if (back_end.target() == vir::Target::A64Darwin)
        return b.offset(elements, 8 - static_cast<int64_t>(cookie));
    if (context.microsoft_layout())
        return b.offset(elements, -static_cast<int64_t>(cookie));
    return b.offset(elements, -int64_t{word_bytes()});
}

Value Lowering::call_with(Function f, const OwnedArray<Value> &given,
                          FunctionBuilder &b)
{
    CallShape shape{.returns = f.return_type(),
                    .convention = f.parameters().declared().convention};
    shape.declare(f.parameters());
    AbiSignature abi;
    abi_signature(shape, abi);
    if (abi.described != Described::Whole || abi.result.aggregate ||
        f.parameters().variadic() || f.first_sized_parameter() ||
        given.size() != abi.groups.size()) {
        refuse(f.where(), "abi:calls",
               "an allocation or deallocation function of this signature");
        return b.integer(vir::Type::Ptr, 0);
    }
    OwnedArray<Value> pieces;
    for (uint32_t i = 0; i < given.size(); i++) {
        const Passed &passed = abi.groups[i].passed;
        if (passed.aggregate)
            append_pieces(given[i], shape.parameters[i].type, passed, pieces,
                          b);
        else if (codegen::gen::scalar_size(passed.scalar) == 4)
            pieces.append(b.to_piece(to_word(given[i], b), passed.scalar));
        else
            pieces.append(b.to_piece(given[i], passed.scalar));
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
        /* (its alignment, which the new-expression passed unwritten) */
        if (d.function.parameters().size() == d.count + 2)
            given.append(word(d.alignment, b));
        for (uint32_t i = 0; i < d.count; i++)
            given.append(deallocation_arguments[d.first + i]);
        (void)call_with(d.function, given, b);
        return;
    }
    if (d.usual.sized && !d.size) {
        refuse(d.function.where(), "expr.delete",
               "the arguments of this deallocation function");
        return;
    }
    if (d.usual.destroying) {
        Parameter tag = *std::next(d.function.parameters().begin());
        given.append(temporary(tag.type.unqualified(), b));
    }
    if (d.usual.sized)
        given.append(*d.size);
    if (d.usual.aligned)
        given.append(word(d.alignment, b));
    if (d.function.is_replaceable_allocation())
        b.allocation_next();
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
    uint32_t mark = live.size();
    for (uint32_t i = 0; i < placement; i++) {
        Expression argument = e.operand(start + i);
        Type type = types[given.size()];
        Value value;
        if (type.as_class()) {
            value = temporary(type, b);
            initialize_object(argument, value, false, b);
            Passed p;
            bool handed = destroyed_by_callee(type);
            if (handed || (passed_as(type, false, p) && p.by_address &&
                           !trivially_destructible(type)))
                live.append({.of = type,
                             .at = value,
                             .unwinding_only = handed,
                             .argument = handed,
                             .parameter = !handed});
        } else {
            value = initial_value(type, argument, b);
        }
        given.append(value);
        if (keep)
            deallocation_arguments.append(value);
    }
    hand_over(mark, b);
    if (e.new_form().replaceable && !e.new_form().may_be_null)
        b.allocation_next();
    return call_with(f, given, b);
}

/* [expr.new]/16: the elements' bytes and the cookie's, all ones when they
   do not fit: no allocation function has that many ([expr.new]/9) */
Value Lowering::array_bytes(Value count, uint64_t element, uint64_t cookie,
                            uint64_t least, FunctionBuilder &b)
{
    if (element == 1 && !cookie && !least)
        return count;
    Place size = word_at(b.slot(8, 8));
    /* (size_t's greatest value) */
    uint64_t greatest = UINT64_MAX >> (64 - 8 * word_bytes());
    b.store(size, word(greatest, b));
    BlockLabel fits = b.label();
    BlockLabel done_ = b.label();
    /* ([expr.new]/9: a bound too small for the clauses is erroneous too) */
    if (least) {
        BlockLabel holds = b.label();
        b.branch_if(b.compare(Compare::Gt, word(least, b), count, false), done_,
                    holds);
        b.place(holds);
    }
    /* ([ext:gnu_zero_length_array]: elements of no bytes fit any count) */
    uint64_t most = greatest;
    if (element)
        most = (greatest - cookie) / element;
    b.branch_if(b.compare(Compare::Gt, count, word(most, b), false), done_,
                fits);
    b.place(fits);
    Value bytes = b.binary(Binary::Mul, count, word(element, b), false, false);
    b.store(size, b.binary(Binary::Add, bytes, word(cookie, b), false, false));
    b.branch(done_);
    b.place(done_);
    return b.load(size);
}

/* a string literal given to elements of type `element` at once */
static bool is_string_copy(Expression e, Type element)
{
    return e.kind() == ExpressionKind::LvalueToRvalue && e.type().as_array() &&
           !element.as_array() &&
           e.operand().kind() == ExpressionKind::StringLiteral;
}

/* [expr.new]/22: the `count` elements of type `element` from `first` on,
   each initialized; those made are destroyed if a later one's
   initialization throws ([except.ctor]/3) */
void Lowering::initialize_new_array(Expression e, Value first, Value count,
                                    Type element, FunctionBuilder &b)
{
    Type innermost = element;
    auto initializer = e.object_initializer();
    /* (the new array's elements may be arrays, initialized one by one) */
    if (initializer && initializer->kind() == ExpressionKind::Aggregate &&
        initializer->type().as_array())
        element = initializer->type().as_array()->element();
    /* (a list for no elements) */
    if (initializer && initializer->kind() == ExpressionKind::Aggregate &&
        !initializer->argument_count())
        return;
    auto c = element.as_class();
    if (!initializer && (!c || c->has_trivial_default_constructor()))
        return;
    uint64_t size = context.layout(element)->size;
    Value bytes =
        b.binary(Binary::Mul, count, word(context.layout(innermost)->size, b),
                 false, false);
    Value end = b.offset(first, bytes);
    Value cursor = b.slot(8, 8);
    b.store(pointer_place(cursor), first);
    uint32_t mark = live.size();
    if (!trivially_destructible(element)) {
        LiveObject made{.of = innermost,
                        .at = first,
                        .kind = LiveObject::Kind::Elements,
                        .unwinding_only = true};
        made.extent = cursor;
        live.append(made);
    }
    /* [dcl.init.string]: the elements a string literal initializes, then
       zeros: the whole array, of a constant bound */
    if (initializer && is_string_copy(*initializer, element)) {
        copy_array(*initializer, first, b);
        live.resize(mark);
        return;
    }
    /* the clauses' elements, then the rest's */
    if (initializer && initializer->type().as_array() &&
        initializer->kind() == ExpressionKind::Aggregate) {
        uint32_t clauses = initializer->argument_count() - 1;
        for (uint32_t i = 0; i < clauses; i++) {
            Value current = b.load(pointer_place(cursor));
            uint32_t inner = live.size();
            Expression clause = initializer->argument(i);
            uint64_t step = size;
            if (is_string_copy(clause, element)) {
                copy_array(clause, current, b);
                step = context.layout(clause.type())->size;
            } else {
                initialize(element, clause, current, false, b);
            }
            end_full_expression(inner, b);
            b.store(pointer_place(cursor),
                    b.offset(current, static_cast<int64_t>(step)));
        }
        initializer = initializer->argument(clauses);
    }
    BlockLabel test = b.label();
    BlockLabel body = b.label();
    BlockLabel done_ = b.label();
    b.branch(test);
    b.place(test);
    Value current = b.load(pointer_place(cursor));
    b.branch_if(b.compare(Compare::Ne, current, end, false), body, done_);
    b.place(body);
    uint32_t inner = live.size();
    if (initializer)
        initialize(element, *initializer, current, false, b);
    else
        default_initialize(element, current, b);
    end_full_expression(inner, b);
    b.store(pointer_place(cursor),
            b.offset(current, static_cast<int64_t>(size)));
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
        count = from_word(expression(*bound, b), false, b);
        uint64_t least = 0;
        if (auto listed = e.object_initializer();
            listed && listed->type().as_array() &&
            listed->kind() == ExpressionKind::Aggregate) {
            Type each = listed->type().as_array()->element();
            for (uint32_t i = 0; i + 1 < listed->argument_count(); i++) {
                Expression clause = listed->argument(i);
                uint64_t given = 1;
                if (is_string_copy(clause, each))
                    given = clause.type().as_array()->bound();
                least += given;
            }
        }
        size = array_bytes(*count, context.layout(allocated)->size, cookie,
                           least, b);
        if (elements.count != 1)
            count = b.binary(Binary::Mul, *count, word(elements.count, b),
                             false, false);
    } else if (allocated.as_array()) {
        count = word(elements.count, b);
    }
    bool freed = form.deallocated && back_end.exceptions();
    uint32_t kept = deallocation_arguments.size();
    Value storage;
    if (form.reserved)
        storage = expression(e.operand(e.placement_start()), b);
    else
        storage = allocate(e, size, layout.alignment,
                           freed && form.placement_deallocation, b);
    if (failed)
        return storage;
    Place result = pointer_place(b.slot(8, 8));
    b.store(result, storage);
    /* [expr.new]/23: a null result of a non-throwing allocation function
       is the new-expression's */
    BlockLabel done_ = b.label();
    BlockLabel none_made = done_;
    if (form.may_be_null) {
        none_made = b.label();
        BlockLabel made = b.label();
        b.branch_if(is_null(storage, b), none_made, made);
        b.place(made);
    }
    uint32_t mark = live.size();
    if (freed) {
        deallocations.append({.function = e.deallocation_function(),
                              .storage = storage,
                              .size = size,
                              .alignment = layout.alignment,
                              .usual = {.sized = form.deallocation_sized,
                                        .aligned = form.deallocation_aligned},
                              .placement = form.placement_deallocation,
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
            b.store(word_at(b.offset(first, -static_cast<int64_t>(cookie))),
                    word(layout.size, b));
        store_word(cookie_count(first, cookie, b), *count, b);
        b.store(result, first);
    }
    auto initializer = e.object_initializer();
    if (count) {
        initialize_new_array(e, first, *count, elements.of, b);
    } else if (initializer) {
        initialize(allocated, *initializer, first, false, b);
    } else {
        default_initialize(allocated, first, b);
    }
    if (freed)
        retire(mark);
    if (form.may_be_null) {
        /* (the temporaries of the initializer: none made where the storage
           is null) */
        (void)flag_conditional_temporaries(mark, b);
        if (!b.is_terminated())
            b.branch(done_);
        b.place(none_made);
        clear_conditional_flags(mark, live.size(), b);
    }
    if (!b.is_terminated())
        b.branch(done_);
    b.place(done_);
    return b.load(result);
}

/* [class.virtual]/16: the final overrider of class `c`'s destructor
   called, the complete object one or the `deleting` one after it
   ([abi:vtable-components]) */
void Lowering::destroy_virtually(Class c, bool deleting, Value at,
                                 FunctionBuilder &b)
{
    /* (Microsoft's: one entry, ??_E, told which) */
    if (context.microsoft_layout()) {
        (void)destroy_through_table(
            c, Flags<DeletingFlag>().with(DeletingFlag::Free, deleting), at, b);
        return;
    }
    uint32_t place =
        *c.virtual_destructor_slot() + static_cast<uint32_t>(deleting);
    Value entry =
        b.offset(b.load(pointer_place(at)), int64_t{word_bytes()} * place);
    call_destructor(b.load(pointer_place(entry)), deleting, at,
                    destruction_throws(c), b);
}

/* Microsoft's: `flags` of DeletingFlag.  The result is the object destroyed, of
   which that of class `c` at `at` is a base */
Value Lowering::destroy_through_table(Class c, Flags<DeletingFlag> flags,
                                      Value at, FunctionBuilder &b)
{
    auto slot = virtual_slot(c, c.destructor());
    if (!slot)
        return at;
    AbiSignature abi;
    abi_signature({.member = true,
                   .returns_object = true,
                   .hidden = CallShape::Hidden::Flags},
                  abi);
    Value object = slot_object(at, c, *slot, b);
    Value entry = b.offset(b.load(pointer_place(object)),
                           int64_t{word_bytes()} * slot->index);
    Value callee = b.load(pointer_place(entry));
    std::array<Value, 2> given = {
        b.to_piece(object, Scalar::Ptr),
        b.to_piece(b.integer(vir::Type::I32, flags.raw()), Scalar::I32)};
    before_call(destruction_throws(c), b);
    Value made = b.call(callee, abi.signature, given.data(), given.size(),
                        Scalar::Ptr, true);
    b.unwind_to({});
    return made;
}

void Lowering::call_destructor(Value callee, bool deleting, Value at,
                               bool may_throw, FunctionBuilder &b)
{
    AbiSignature abi;
    bool returns = !deleting && structor_returns_object(true);
    abi_signature({.member = true, .returns_object = returns}, abi);
    Value object = b.to_piece(at, Scalar::Ptr);
    before_call(may_throw, b);
    (void)b.call(callee, abi.signature, &object, 1, abi.result.scalar,
                 abi.has_result);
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
    Elements elements = elements_of(e.deleted_type());
    auto c = elements.of.as_class();
    auto complete = context.layout(elements.of);
    BlockLabel work = b.label();
    BlockLabel done_ = b.label();
    b.branch_if(is_null(object, b), done_, work);
    b.place(work);
    uint32_t mark = live.size();
    /* [expr.delete]/5, /7: of void or of an incomplete class no destructor
       runs and the size is unknown */
    if (!complete) {
        deallocate({.function = e.deallocation_function(),
                    .storage = object,
                    .size = none_value,
                    .alignment = 1,
                    .usual = form.usual},
                   b);
        b.branch(done_);
        b.place(done_);
        return;
    }
    ObjectLayout layout = *complete;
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
                       .alignment = layout.alignment,
                       .usual = form.usual};
    if (form.usual.destroying) {
        deallocate(freed, b);
    } else if (form.virtual_ && context.microsoft_layout()) {
        /* /11: freed there, where the most derived object's size is known */
        (void)destroy_through_table(
            *c, {DeletingFlag::Free, DeletingFlag::Global}, object, b);
    } else if (form.virtual_) {
        /* /11: the global function, on the most derived object: its place
           is read before the destructor changes the table */
        Value table = b.load(pointer_place(object));
        Value top = load_word(b.offset(table, -2 * int64_t{word_bytes()}), b);
        freed.storage = b.offset(object, top);
        guard_storage(freed);
        destroy_virtually(*c, false, object, b);
        live.resize(mark);
        deallocate(freed, b);
    } else if (form.array) {
        /* ([impl.clang]: Microsoft's ABI keeps no count for a sized
           deallocation function's sake, which is given an element's) */
        if (!context.microsoft_layout())
            freed.size = none_value;
        if (form.cookie) {
            uint64_t cookie = cookie_bytes(elements.of);
            freed.storage = b.offset(object, -static_cast<int64_t>(cookie));
            Value count = load_word(cookie_count(object, cookie, b), b);
            Value bytes = b.binary(Binary::Mul, count, word(layout.size, b),
                                   false, false);
            freed.size =
                b.binary(Binary::Add, bytes, word(cookie, b), false, false);
            if (c && c->has_nontrivial_destructor()) {
                guard_storage(freed);
                Value extent = b.slot(8, 8);
                b.store(pointer_place(extent), b.offset(object, bytes));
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

/* the destructor's body, then what an exception out of it leaves to do */
void Lowering::destructor_body(const DestructorBody &body)
{
    Class c = body.of;
    begin_function(body.symbol, !destruction_throws(c));
    AbiSignature abi;
    bool flags = body.deleting && context.microsoft_layout();
    bool returns = flags || (!body.deleting && structor_returns_object(true));
    CallShape shape{.member = true, .returns_object = returns};
    if (flags)
        shape.hidden = CallShape::Hidden::Flags;
    abi_signature(shape, abi);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, abi.signature);
    OwnedArray<Value> incoming;
    incoming_pieces(abi, incoming, b);
    Value object = incoming[object_group];
    if (returns)
        returned_object = object;
    if (auto declared = c.destructor())
        lowered = *declared;
    instrument(body.symbol, b);
    if (flags) {
        object = b.offset(object, -given_past(c, c.destructor()));
        vector_deleting_body(
            c, object, b.from_piece(incoming[abi.hidden_group], Scalar::I32),
            b);
        if (!failed)
            (void)finish_body(c.where(), built, b);
        return;
    }
    if (body.deleting)
        free_object(c, object, b);
    else
        destroy_complete_object(c, object, b);
    (void)finish_void_body(c.where(), built, b);
}

/* [class.dtor]/14: "and, if X is the type of the most derived class
   ([class.base.init]), its destructor calls the destructors for X's virtual
   base classes", in the reverse order of their construction */
void Lowering::destroy_complete_object(Class c, Value object,
                                       FunctionBuilder &b)
{
    OwnedArray<Class> order;
    construction_order(c, order);
    for (Class base : order) {
        uint64_t offset = c.virtual_base(base)->offset;
        constructed(Type::of_class(base),
                    b.offset(object, static_cast<int64_t>(offset)),
                    base_subobject(c, base, offset, b));
    }
    /* [except.ctor]/3: the ones left are destroyed when one throws */
    Restore<Optional<uint32_t>> depth(unwinding_depth, live.size());
    BaseSubobject own;
    if (!context.microsoft_layout())
        own.vtt = b.symbol_address(vtt_symbol(c).reference());
    call_structor(destructor_symbol(c, false), true,
                  destructor_object(c, object, false, b), b,
                  destruction_throws(c), own, hidden_parameter(c, true, false));
    for (Class base : std::views::reverse(order)) {
        if (!base.has_nontrivial_destructor())
            continue;
        if (back_end.exceptions())
            unwinding_depth = *unwinding_depth - 1;
        uint64_t offset = c.virtual_base(base)->offset;
        destroy(base, b.offset(object, static_cast<int64_t>(offset)), b,
                base_subobject(c, base, offset, b));
    }
    live.resize(0);
}

/* [class.dtor]/16: the object destroyed, then freed by the deallocation
   function the analysis chose; a destroying one destroys the object itself */
void Lowering::free_object(Class c, Value object, FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(Type::of_class(c));
    auto chosen = c.deallocation();
    if (!chosen) {
        refuse(c.where(), "class.dtor",
               "the deallocation function of this virtual destructor");
        return;
    }
    if (chosen->function) {
        Function function = *chosen->function;
        if (!function.body() && function.instantiated_from()) {
            refuse(function.where(), "class.dtor",
                   "a member of a class template that a virtual destructor "
                   "uses");
            return;
        }
        Deallocation freed{.function = function,
                           .storage = object,
                           .size = word(layout.size, b),
                           .alignment = layout.alignment,
                           .usual = chosen->parameters};
        if (chosen->parameters.destroying) {
            /* (a base's takes a pointer to the base) */
            Class of = *function.member_of();
            if (!(of == c))
                freed.storage = base_address(object, c, of, b);
        } else {
            guard_storage(freed);
            destroy(c, object, b);
            live.resize(0);
        }
        deallocate(freed, b);
        return;
    }
    if (destruction_throws(c) && back_end.exceptions())
        refuse(c.where(), "expr.delete",
               "a deleting destructor of a destructor that may throw");
    destroy(c, object, b);
    if (context.microsoft_layout()) {
        free_as_global(c, object, false, word(layout.size, b), b);
        return;
    }
    std::array<Value, 3> given = {object, word(layout.size, b),
                                  word(layout.alignment, b)};
    runtime_call("_ZdlPvmSt11align_val_t", {given.data(), given.size()},
                 none_value, false, b);
}

} // namespace cplusplus::sema

} // extern "C++"
