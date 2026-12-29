/*
 * microsoft-exceptions.cpp: what Microsoft's run-time library is told of an
 * exception thrown ([msvc.throw]): the types a handler may catch it as, and
 * how it is copied and destroyed.  The handlers themselves are found by our
 * __vccxx_handler (runtime/seh-handler.c), which reads the call-site tables
 * of exceptions.cpp's landing pads and these handler types.
 */
module;

#include <array>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* a type caught or thrown as the library's records have it: without the
   qualifiers of the object a pointer points to, which are apart */
Lowering::ExceptionType Lowering::exception_type(Type type) const
{
    ExceptionType out{.type = context.unqualified(type)};
    auto pointer = out.type.as_pointer();
    auto member = out.type.as_member_pointer();
    if (!pointer && !member)
        return out;
    Type pointee = out.type;
    if (pointer)
        pointee = pointer->pointee();
    else
        pointee = member->member_type();
    if (pointee.as_function_type())
        return out;
    if (pointee.is_const())
        out.qualifiers |= ExceptionType::const_pointee;
    if (pointee.is_volatile())
        out.qualifiers |= ExceptionType::volatile_pointee;
    pointee = context.unqualified(pointee);
    if (pointer)
        out.type = context.pointer_to(pointee);
    else
        out.type = context.member_pointer_to(member->class_type(), pointee);
    return out;
}

Symbol Lowering::exception_record(const OwnedBuffer &name,
                                  const ObjectData &data, bool unit_local)
{
    ObjectLinkage linkage = ObjectLinkage::Vague;
    if (unit_local)
        linkage = ObjectLinkage::Internal;
    return back_end.defined_data(name, data, 4, linkage);
}

/* the function that copies an exception object of class `c`, `name` its
   symbol.  None: its bytes are, or it cannot be */
Optional<Symbol> Lowering::exception_copy(Class c, OwnedBuffer &name)
{
    auto copy = context.exception_copy(c);
    if (!copy || copy->kind() != ExpressionKind::Construct)
        return none_value;
    Function constructor = copy->called();
    if (copy->argument_count() == 1) {
        SymbolName(context, name.get()).symbol(constructor);
        return constructor_symbol(constructor, true);
    }
    /* (with default arguments: a function of one parameter) */
    MicrosoftMangler mangler(context, name.get());
    mangler.copy_closure_symbol(c,
                                context.reference_to(Type::of_class(c), true));
    for (const CopyClosure &made : copy_closures)
        if (made.of == c)
            return made.symbol;
    Symbol made = back_end.inline_function(name.data(), name.size(),
                                           mangler.unit_local());
    copy_closures.append({.of = c, .symbol = made});
    return made;
}

void Lowering::copy_closure(const CopyClosure &closure)
{
    CallShape shape{.member = true,
                    .hidden = hidden_parameter(closure.of, false, true)};
    shape.parameters.append(
        {.type = context.reference_to(Type::of_class(closure.of), true)});
    AbiSignature abi;
    abi_signature(shape, abi);
    begin_function(closure.symbol, false);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, abi.signature);
    OwnedArray<Value> incoming;
    incoming_pieces(abi, incoming, b);
    caught_object = incoming[abi.groups[abi.places[0]].first_piece];
    initialize_object(*context.exception_copy(closure.of),
                      incoming[object_group], false, b);
    end_full_expression(0, b);
    (void)finish_void_body(closure.of.where(), built, b);
}

/* one type an exception may be caught as (_CT): `type`, the object at
   `where` in the exception object or, of a pointer to a class, in the one
   it points to */
Symbol Lowering::catchable_type(Type type, const MicrosoftBase &where)
{
    for (const CatchableType &made : catchable_types)
        if (made.type == type && made.where == where)
            return made.symbol;
    static constexpr uint32_t is_scalar = 1;
    static constexpr uint32_t has_virtual_bases = 4;
    static constexpr uint32_t is_bad_alloc = 16;
    uint32_t properties = 0;
    auto c = type.as_class();
    if (!c)
        properties = is_scalar;
    Optional<Class> object = c;
    if (auto pointer = type.as_pointer())
        object = pointer->pointee().as_class();
    if (object && Type::of_class(*object).is_complete() &&
        object->has_virtual_bases())
        properties |= has_virtual_bases;
    ObjectData data(28);
    OwnedBuffer name, copied;
    MicrosoftMangler mangler(context, name.get());
    print(name.get(), "_CT");
    mangler.type_descriptor_symbol(type);
    if (std::string_view(name.data(), name.size()) ==
        "_CT??_R0?AVbad_alloc@std@@@8")
        properties |= is_bad_alloc;
    data.store_image_address(4, type_info(type));
    if (c)
        if (auto copy = exception_copy(*c, copied)) {
            data.store_image_address(24, *copy);
            common::buffer_append(name.get(), copied.data(), copied.size());
        }
    uint64_t size = context.layout(type)->size;
    print(name.get(), size);
    bool in_virtual = where.table_pointer >= 0;
    if (where.within || in_virtual)
        print(name.get(), where.within);
    if (in_virtual)
        print(name.get(), where.table_pointer, where.table_entry);
    data.store_integer(0, properties, 4);
    data.store_integer(8, static_cast<uint32_t>(where.within), 4);
    data.store_integer(12, static_cast<uint32_t>(where.table_pointer), 4);
    data.store_integer(16, static_cast<uint32_t>(where.table_entry), 4);
    data.store_integer(20, size, 4);
    Symbol made = exception_record(name, data, mangler.unit_local());
    catchable_types.append({.type = type, .where = where, .symbol = made});
    return made;
}

/* [except.handle]/3: the types an exception of type `type` may be caught
   as, itself first: of a class, the unambiguous public base classes; of a
   pointer to one, pointers to those; of any object pointer, void * */
void Lowering::catchable_as(Type type, OwnedArray<Symbol> &out)
{
    auto pointer = type.as_pointer();
    Optional<Class> c = type.as_class();
    if (pointer)
        c = pointer->pointee().as_class();
    if (c && Type::of_class(*c).is_complete()) {
        OwnedArray<HierarchyEntry> entries;
        class_hierarchy(*c, entries);
        IndexSet<DeclarationIndex> listed;
        for (const HierarchyEntry &entry : entries) {
            if ((entry.flags & (HierarchyEntry::private_on_path |
                                HierarchyEntry::is_ambiguous)) ||
                !listed.insert(entry.of.index()))
                continue;
            Type caught = Type::of_class(entry.of);
            if (pointer)
                caught = context.pointer_to(caught);
            MicrosoftBase where = entry.where(*c);
            where.flags = 0;
            out.append(catchable_type(caught, where));
        }
    } else {
        out.append(catchable_type(type, {}));
    }
    Type address = context.pointer_to(Type::fundamental(FundamentalType::Void));
    if (type == Type::fundamental(FundamentalType::StdNullptrT) ||
        (pointer && !pointer->pointee().as_function_type() &&
         !(type == address)))
        out.append(catchable_type(address, {}));
}

/* the list of those (_CTA), `count` its length */
Symbol Lowering::catchable_list(Type type, uint32_t &count)
{
    for (const CatchableList &made : catchable_lists)
        if (made.type == type) {
            count = made.count;
            return made.symbol;
        }
    OwnedArray<Symbol> types;
    catchable_as(type, types);
    count = types.size();
    ObjectData data(4 + 4 * count);
    data.store_integer(0, count, 4);
    for (uint32_t i = 0; i < count; i++)
        data.store_image_address(4 + 4 * i, types[i]);
    OwnedBuffer name;
    print(name.get(), "_CTA", count);
    MicrosoftMangler mangler(context, name.get());
    mangler.thrown_type(type);
    Symbol made = exception_record(name, data, mangler.unit_local());
    catchable_lists.append({.type = type, .count = count, .symbol = made});
    return made;
}

/* what _CxxThrowException is given with an exception object of type `type`
   (_TI) */
Symbol Lowering::throw_information(Type type)
{
    ExceptionType thrown = exception_type(type);
    for (const ThrowInformation &made : throw_informations)
        if (made.of == thrown)
            return made.symbol;
    uint32_t count = 0;
    Symbol types = catchable_list(thrown.type, count);
    OwnedBuffer name;
    print(name.get(), "_TI", count);
    if (thrown.qualifiers & ExceptionType::const_pointee)
        print(name.get(), "C");
    if (thrown.qualifiers & ExceptionType::volatile_pointee)
        print(name.get(), "V");
    MicrosoftMangler mangler(context, name.get());
    mangler.thrown_type(thrown.type);
    ObjectData data(16);
    data.store_integer(0, thrown.qualifiers, 4);
    if (auto c = type.as_class(); c && c->has_nontrivial_destructor())
        data.store_image_address(4, destructor_symbol(*c, true));
    data.store_image_address(12, types);
    Symbol made = exception_record(name, data, mangler.unit_local());
    throw_informations.append({.of = thrown, .symbol = made});
    return made;
}

/* the type a handler catches, for __vccxx_handler: its pointee's qualifiers
   and its descriptor */
Symbol Lowering::handler_type(Type type)
{
    ExceptionType caught = exception_type(type);
    for (const ThrowInformation &made : handler_types)
        if (made.of == caught)
            return made.symbol;
    ObjectData data(8);
    data.store_integer(0, caught.qualifiers, 4);
    data.store_image_address(4, type_info(caught.type));
    OwnedBuffer name;
    print(name.get(), "handler_type$", handler_types.size());
    Symbol made = exception_record(name, data, true);
    handler_types.append({.of = caught, .symbol = made});
    return made;
}

/* the object is in this function's frame, where it stays while a handler
   runs: that is on top of what threw ([except.throw]/4 leaves the memory
   to the implementation) */
void Lowering::throw_microsoft(Optional<Expression> operand, Type type,
                               const ObjectLayout &layout, FunctionBuilder &b)
{
    std::array<Value, 2> given = {b.integer(vir::Type::Ptr, 0),
                                  b.integer(vir::Type::Ptr, 0)};
    if (operand) {
        /* (a coroutine's frame may be gone before the handler ends) */
        uint32_t resumed = resumptions.size();
        {
            Restore<bool> on_stack(b.on_stack, true);
            given[0] = b.slot(layout.size, layout.alignment);
        }
        initialize_exception(*operand, type, given[0], b);
        if (suspending.active && resumptions.size() != resumed)
            refuse(operand->where(), "expr.await",
                   "a throw-expression that awaits, by Microsoft's ABI");
        given[1] = b.symbol_address(throw_information(type).reference());
    }
    runtime_call("_CxxThrowException", {given.data(), given.size()}, none_value,
                 true, b);
    b.trap();
}

/* where the stack ends in the try blocks being lowered, up to the handler
   that is: a handler runs below what threw, and its end goes back there */
void Lowering::keep_stack(FunctionBuilder &b)
{
    Optional<Value> end;
    for (uint32_t i = live.size(); i-- > 0;) {
        const LiveObject &entry = live[i];
        if (entry.kind == LiveObject::Kind::Handled)
            return;
        if (entry.kind != LiveObject::Kind::Try)
            continue;
        auto kept = try_regions[entry.action].stack;
        if (!kept)
            continue;
        if (!end)
            end = b.stack_save();
        b.store({.address = *kept, .scalar = Scalar::Ptr, .align = 8}, *end);
    }
}

/* the object the handler of `handled` is entered for, whose address the
   library's record of the exception begins with; `copied`: `variable` is a
   copy of it */
void Lowering::begin_microsoft_handler(const LiveObject &handled,
                                       Optional<Variable> variable, bool copied,
                                       FunctionBuilder &b)
{
    live.append(handled);
    caught_object =
        b.load({.address = handled.at, .scalar = Scalar::Ptr, .align = 8});
    if (copied) {
        /* [except.terminate]/1.1 */
        Restore<bool> terminates(cleaning_up, true);
        local_variable(*variable, b);
    }
    runtime_call("__vccxx_begin_catch", {&handled.at, 1}, none_value, false, b);
    if (variable && !copied)
        local_variable(*variable, b);
}

/* [except.handle]/7: the handler of `handled` is left, by an exception where
   `cleaning_up` */
void Lowering::end_microsoft_handler(const LiveObject &handled,
                                     FunctionBuilder &b)
{
    const char *function = "__vccxx_end_catch";
    if (cleaning_up)
        function = "__vccxx_end_catch_unwinding";
    runtime_call(function, {&handled.at, 1}, none_value, false, b);
    if (!cleaning_up)
        b.stack_restore(b.load({.address = *try_regions[handled.action].stack,
                                .scalar = Scalar::Ptr,
                                .align = 8}));
}

} // namespace cplusplus::sema2

} // extern "C++"
