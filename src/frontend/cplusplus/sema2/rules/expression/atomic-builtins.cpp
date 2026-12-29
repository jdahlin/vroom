/*
 * atomic-builtins.cpp: [impl.clang] the signatures of GNU's __atomic_ and
 * __sync_ builtins (GCC's manual, "Built-in Functions for Memory Model
 * Aware Atomic Operations" and "Legacy __sync Built-in Functions"), by the
 * type of the object their first argument points to
 * (builtin-signatures.h).
 */
module;

#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_declaration;
import :rules_initialization;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

/* [support.atomic], [impl.clang]: the memory orders are 0 (relaxed) to 5
   (seq_cst); what a load, a store and a failed comparison cannot have */
enum class OrderOf : uint8_t { Any, Load, Store, Failure };

static bool valid_order(OrderOf of, uint64_t order)
{
    switch (of) {
    case OrderOf::Any:
        return order <= 5;
    case OrderOf::Load:
        return order <= 5 && order != 3 && order != 4;
    case OrderOf::Store:
        return order == 0 || order == 3 || order == 5;
    case OrderOf::Failure:
        return order <= 5 && order != 3 && order != 4;
    }
    return true;
}

/* what argument `i`, a memory order, may be of `builtin` */
static OrderOf order_of(BuiltinId id, uint32_t i, uint32_t count)
{
    switch (id) {
    case BuiltinId::AtomicLoad:
    case BuiltinId::AtomicLoadN:
        return OrderOf::Load;
    case BuiltinId::AtomicStore:
    case BuiltinId::AtomicStoreN:
    case BuiltinId::AtomicClear:
        return OrderOf::Store;
    case BuiltinId::AtomicCompareExchange:
    case BuiltinId::AtomicCompareExchangeN:
        if (i + 1 == count)
            return OrderOf::Failure;
        return OrderOf::Any;
    default:
        return OrderOf::Any;
    }
}

/* the memory orders, the last arguments, from `i`: integers of the call
   alone, a constant one warned of when the operation has no such order */
Checked BuiltinSignatures::pass_order(uint32_t i)
{
    for (; i < arguments.size(); i++) {
        parameters.append(Type::fundamental(FundamentalType::Int));
        InitializationRules initialization(context);
        auto read = initialization.pointer_value(arguments[i]);
        if (!read)
            return read.failure();
        if (read->is_value_dependent() ||
            !(read->type().is_integral() ||
              read->type().is_unscoped_enumeration()))
            continue;
        auto order = initialization.constant_value(*read);
        if (!order)
            return order.failure();
        if (!*order || valid_order(order_of(builtin.id, i, arguments.size()),
                                   (**order).low))
            continue;
        const char *what = "memory order argument to atomic operation is "
                           "invalid";
        if (order_of(builtin.id, i, arguments.size()) == OrderOf::Failure)
            what = "failure memory order argument to atomic operation is "
                   "invalid";
        context.warning(arguments[i].where(), "atomic-memory-ordering", what);
    }
    return done;
}

static bool is_generic(BuiltinId id)
{
    return id == BuiltinId::AtomicLoad || id == BuiltinId::AtomicStore ||
           id == BuiltinId::AtomicExchange ||
           id == BuiltinId::AtomicCompareExchange;
}

static bool loads(BuiltinId id)
{
    return id == BuiltinId::AtomicLoad || id == BuiltinId::AtomicLoadN;
}

static bool adds(BuiltinId id)
{
    return id == BuiltinId::AtomicFetchAdd || id == BuiltinId::AtomicFetchSub ||
           id == BuiltinId::AtomicFetchAddElements ||
           id == BuiltinId::AtomicFetchSubElements ||
           id == BuiltinId::AtomicAddFetch || id == BuiltinId::AtomicSubFetch;
}

static bool extremum(BuiltinId id)
{
    return id == BuiltinId::AtomicFetchMin || id == BuiltinId::AtomicFetchMax ||
           id == BuiltinId::AtomicMinFetch || id == BuiltinId::AtomicMaxFetch;
}

static bool moves(BuiltinId id)
{
    return id == BuiltinId::AtomicLoadN || id == BuiltinId::AtomicStoreN ||
           id == BuiltinId::AtomicExchangeN ||
           id == BuiltinId::AtomicCompareExchangeN ||
           id == BuiltinId::AtomicInit;
}

/* [impl.clang]: the floating-point types the operations take: not x87's
   long double */
bool BuiltinSignatures::atomic_floating(Type type) const
{
    if (!type.is_floating_point())
        return false;
    return type.representation() != FundamentalType::LongDouble ||
           context.float_format(FundamentalType::LongDouble) !=
               common::FloatFormat::X87Extended;
}

/* clang's error of a fetch-and-op of a value of no type it takes */
Checked BuiltinSignatures::atomic_operand_type(Type value, bool c11,
                                               Type object)
{
    bool integer = value.is_integral() || value.is_unscoped_enumeration();
    bool takes = integer;
    const char *kinds = "integer";
    if (adds(builtin.id)) {
        takes = integer || value.as_pointer() || atomic_floating(value);
        kinds = "integer, pointer or supported floating point type";
    } else if (extremum(builtin.id)) {
        takes = integer || atomic_floating(value);
        kinds = "integer or supported floating point type";
    } else if (moves(builtin.id)) {
        takes = integer || value.as_pointer() || atomic_floating(value);
        kinds = "integer, pointer or supported floating point type";
        if (c11)
            takes = true;
    }
    if (takes)
        return done;
    const char *of = "";
    if (c11)
        of = "atomic ";
    return context.ill_formed(place, "expr.call",
                              "address argument to atomic operation must be a "
                              "pointer to {}{} ('{}' invalid)",
                              of, kinds, object);
}

/* the first argument's pointer */
Analysed<Type> BuiltinSignatures::atomic_pointee()
{
    auto pointer = passed(0).as_pointer();
    if (!pointer)
        return context.ill_formed(place, "expr.call",
                                  "address argument to atomic builtin must be "
                                  "a pointer ('{}' invalid)",
                                  arguments[0].type());
    return pointer->pointee();
}

/* C11's object: an _Atomic one; its value's type */
Analysed<Type> BuiltinSignatures::c11_object()
{
    auto object = atomic_pointee();
    if (!object)
        return object.failure();
    Type pointer = passed(0);
    if (!object->as_atomic())
        return context.ill_formed(place, "expr.call",
                                  "address argument to atomic operation must "
                                  "be a pointer to _Atomic type ('{}' "
                                  "invalid)",
                                  pointer);
    if (object->is_const() && !loads(builtin.id))
        return context.ill_formed(place, "expr.call",
                                  "address argument to atomic operation must "
                                  "be a pointer to non-const _Atomic type "
                                  "('{}' invalid)",
                                  pointer);
    parameters.append(context.pointer_to(*object));
    return object->atomic_value();
}

/* GNU's object: a plain one whose value the operation reads and writes,
   not const but where it is only loaded */
Analysed<Type> BuiltinSignatures::atomic_object()
{
    auto object = atomic_pointee();
    if (!object)
        return object.failure();
    Type pointer = passed(0);
    Type value = object->unqualified();
    /* [ext:clang_bit_int]: none of a _BitInt */
    if (value.is_integral() && is_bit_int(value.fundamental_type()))
        return context.ill_formed(place, "expr.call",
                                  "argument to atomic builtin of type "
                                  "'_BitInt' is not supported");
    if (is_generic(builtin.id)) {
        if (Checked complete = complete_element(value); !complete)
            return complete.failure();
        auto fault = atomic_value_fault(context, value);
        if (!fault)
            return fault.failure();
        if (*fault)
            return context.ill_formed(
                place, "expr.call",
                "address argument to atomic operation must be a pointer to a "
                "trivially-copyable type ('{}' invalid)",
                pointer);
    } else {
        /* (an _Atomic one is __c11_'s) */
        if (value.as_atomic())
            return context.ill_formed(
                place, "expr.call",
                "address argument to atomic operation must be a pointer to "
                "integer, pointer or supported floating point type ('{}' "
                "invalid)",
                pointer);
        if (Checked takes = atomic_operand_type(value, false, pointer); !takes)
            return takes.failure();
    }
    if (object->is_const() && !loads(builtin.id))
        return context.ill_formed(place, "expr.call",
                                  "address argument to atomic operation must "
                                  "be a pointer to non-const type ('{}' "
                                  "invalid)",
                                  pointer);
    parameters.append(context.pointer_to(*object));
    return value;
}

/* [impl.clang]: the element of a pointer that arithmetic moves: a
   function has the size 1 there */
Checked BuiltinSignatures::complete_element(Type element)
{
    if (element.as_class()) {
        if (Checked made = TemplateRules(context).complete(element); !made)
            return made;
    }
    if (element.as_function_type() || element.is_complete())
        return done;
    return context.ill_formed(place, "expr.call",
                              "incomplete type '{}' where a complete type is "
                              "required",
                              element);
}

Analysed<Type> BuiltinSignatures::atomic()
{
    if (strncmp(builtin.spelling, "__sync_", 7) == 0)
        return sync();
    bool c11 = strncmp(builtin.spelling, "__c11_", 6) == 0;
    Type nothing = Type::fundamental(FundamentalType::Void);
    Type boolean = Type::fundamental(FundamentalType::Bool);
    if (builtin.id == BuiltinId::AtomicTestAndSet ||
        builtin.id == BuiltinId::AtomicClear) {
        /* (of a byte, whatever the pointer's type) */
        parameters.append(
            context.pointer_to(nothing.qualified({.volatile_ = true})));
        if (Checked passed = pass_order(1); !passed)
            return passed.failure();
        if (builtin.id == BuiltinId::AtomicClear)
            return nothing;
        return boolean;
    }
    Analysed<Type> object = Failed{Failure::Diagnosed};
    if (c11)
        object = c11_object();
    else
        object = atomic_object();
    if (!object)
        return object.failure();
    Type value = *object;
    Type result = value;
    if (is_generic(builtin.id)) {
        Type out = context.pointer_to(value);
        Type in = context.pointer_to(value.qualified({.const_ = true}));
        result = nothing;
        switch (builtin.id) {
        case BuiltinId::AtomicLoad:
            parameters.append(out);
            break;
        case BuiltinId::AtomicStore:
            parameters.append(in);
            break;
        case BuiltinId::AtomicExchange:
            parameters.append(in);
            parameters.append(out);
            break;
        default:
            parameters.append(out);
            parameters.append(in);
            parameters.append(boolean);
            result = boolean;
            break;
        }
    } else if (moves(builtin.id)) {
        if (c11) {
            const Type pointer = passed(0);
            if (Checked takes = atomic_operand_type(value, true, pointer);
                !takes)
                return takes.failure();
        }
        switch (builtin.id) {
        case BuiltinId::AtomicLoadN:
            break;
        case BuiltinId::AtomicInit:
            parameters.append(value);
            return nothing;
        case BuiltinId::AtomicStoreN:
            parameters.append(value);
            result = nothing;
            break;
        case BuiltinId::AtomicExchangeN:
            parameters.append(value);
            break;
        default:
            parameters.append(context.pointer_to(value));
            parameters.append(value);
            /* (GNU's `weak`) */
            if (!c11)
                parameters.append(boolean);
            result = boolean;
            break;
        }
    } else {
        if (c11) {
            const Type pointer = passed(0);
            if (Checked takes = atomic_operand_type(value, true, pointer);
                !takes)
                return takes.failure();
            /* (counted in elements; GNU's own ones count bytes) */
            if (auto to = value.as_pointer())
                if (Checked complete = complete_element(to->pointee());
                    !complete)
                    return complete.failure();
        }
        if (value.as_pointer())
            parameters.append(Type::fundamental(context.difference_type()));
        else
            parameters.append(value);
    }
    if (Checked passed = pass_order(parameters.size()); !passed)
        return passed.failure();
    return result;
}

/* the __sync_ ones: every operand of the object's type; more arguments
   (GCC: the objects protected) say nothing */
Analysed<Type> BuiltinSignatures::sync()
{
    auto object = atomic_pointee();
    if (!object)
        return object.failure();
    Type pointer = passed(0);
    Type held = object->unqualified();
    if (!held.is_integral() && !held.is_unscoped_enumeration() &&
        !held.as_pointer())
        return context.ill_formed(place, "expr.call",
                                  "address argument to atomic builtin must be "
                                  "a pointer to integer or pointer ('{}' "
                                  "invalid)",
                                  pointer);
    if (object->is_const())
        return context.ill_formed(place, "expr.call",
                                  "address argument to atomic builtin cannot "
                                  "be const-qualified ('{}' invalid)",
                                  pointer);
    parameters.append(context.pointer_to(*object));
    switch (builtin.id) {
    case BuiltinId::SyncLockRelease:
        return Type::fundamental(FundamentalType::Void);
    case BuiltinId::SyncValCompareAndSwap:
        parameters.append(held);
        parameters.append(held);
        return held;
    case BuiltinId::SyncBoolCompareAndSwap:
        parameters.append(held);
        parameters.append(held);
        return Type::fundamental(FundamentalType::Bool);
    default:
        parameters.append(held);
        return held;
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
