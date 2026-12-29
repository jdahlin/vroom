/*
 * builtin-signatures.cpp: the custom-checked builtins but the atomics
 * (builtin-signatures.h).
 */
module;

#include <array>
#include <bit>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_class;
import :rules_overload;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

static bool is_bool(Type type)
{
    return type.is_integral() &&
           type.fundamental_type() == FundamentalType::Bool;
}

Failed BuiltinSignatures::not_yet(const char *what)
{
    return context.not_yet(place, "expr.call", what);
}

Failed BuiltinSignatures::wrong(uint32_t i, const char *wanted)
{
    return context.ill_formed(place, "expr.call",
                              "argument {} of {} has the type '{}': it shall "
                              "be {}",
                              i + 1, builtin.spelling, arguments[i].type(),
                              wanted);
}

Type BuiltinSignatures::passed(uint32_t i) const
{
    Type type = context.adjusted_parameter(arguments[i].type());
    if (type.as_class())
        return type;
    return type.unqualified();
}

Analysed<Type> BuiltinSignatures::pointee(uint32_t i, const char *wanted)
{
    auto pointer = passed(i).as_pointer();
    if (!pointer)
        return wrong(i, wanted);
    return pointer->pointee();
}

Analysed<Type> BuiltinSignatures::integer(uint32_t i, bool is_unsigned)
{
    Type type = passed(i);
    if (auto e = type.as_enumeration(); e && !e->is_scoped() && !is_unsigned)
        return type;
    if (!type.is_integral())
        return wrong(i, "an integer");
    if (is_unsigned && context.is_signed(type.representation()))
        return wrong(i, "an unsigned integer");
    return type;
}

Analysed<Type> BuiltinSignatures::converted_integer(uint32_t i,
                                                    bool is_unsigned)
{
    if (!passed(i).as_class())
        return integer(i, is_unsigned);
    auto found = UserConversionRules(context, false).to_integral(arguments[i]);
    if (!found)
        return found.failure();
    if (!found->value)
        return wrong(i, "an integer");
    Type type = found->value->type().without_reference().unqualified();
    if (is_unsigned && context.is_signed(type.representation()))
        return wrong(i, "an unsigned integer");
    return type;
}

Analysed<Type> BuiltinSignatures::floating(uint32_t i)
{
    Type type = passed(i);
    if (!type.is_floating_point())
        return wrong(i, "of floating-point type");
    return type;
}

Analysed<uint64_t> BuiltinSignatures::constant(uint32_t i)
{
    ConstantExpressionRules rules(context);
    Expression value = arguments[i];
    if (!value.is_prvalue())
        value = new (context) LvalueToRvalue{value};
    auto folded =
        rules.evaluate(value, ConstantExpressionRules::Report::Refusals);
    if (!folded)
        return folded.failure();
    if (!*folded)
        return wrong(i, "a constant integer");
    common::Int128 number =
        context.integer_of(**folded, value.type().representation());
    if (number > UINT64_MAX || number < INT64_MIN)
        return wrong(i, "an integer of at most 64 bits");
    return static_cast<uint64_t>(number);
}

/* GCC's "Integer Overflow Builtins": the operands two integers of any
   types, the result through a pointer to an integer, neither const nor
   bool */
Analysed<Type> BuiltinSignatures::overflow()
{
    for (uint32_t i = 0; i < 2; i++) {
        auto operand = integer(i, false);
        if (!operand)
            return operand.failure();
        parameters.append(*operand);
    }
    const char *wanted = "a pointer to a non-const integer";
    auto result = pointee(2, wanted);
    if (!result)
        return result.failure();
    bool enumeration = false;
    if (auto e = result->as_enumeration())
        enumeration = !e->is_scoped();
    if (!(result->is_integral() || enumeration) || result->is_const())
        return wrong(2, wanted);
    parameters.append(context.pointer_to(*result));
    return Type::fundamental(FundamentalType::Bool);
}

/* __builtin_clzg(unsigned, int of zero), __builtin_ctzg and
   __builtin_popcountg: an unsigned integer's bits counted */
Analysed<Type> BuiltinSignatures::bit_count()
{
    /* (an unscoped enumeration as it is, of its underlying type) */
    auto counted = integer(0, !passed(0).is_enumeration());
    if (!counted)
        return counted.failure();
    if (context.is_signed(counted->representation()))
        return wrong(0, "an unsigned integer");
    parameters.append(*counted);
    Type count = Type::fundamental(FundamentalType::Int);
    if (arguments.size() == 2) {
        if (passed(1) != count)
            return wrong(1, "an int");
        parameters.append(count);
    }
    return count;
}

/* C23's <stdbit.h> functions of one unsigned integer (C23 7.18), of which
   the rotations take a count too, and __builtin_bswapg and
   __builtin_bitreverseg of any integer */
Analysed<Type> BuiltinSignatures::bit_function()
{
    bool any =
        builtin.id == BuiltinId::Bswapg || builtin.id == BuiltinId::Bitreverseg;
    bool rotates = builtin.id == BuiltinId::StdcRotateLeft ||
                   builtin.id == BuiltinId::StdcRotateRight;
    Analysed<Type> of = Type::placeholder();
    if (rotates)
        of = converted_integer(0, true);
    else
        of = integer(0, !any);
    if (!of)
        return of.failure();
    /* (bswapg and bitreverseg take a bool or an unscoped enumeration as
       it is) */
    if (!any && (is_bool(*of) || of->is_enumeration()))
        return wrong(0, "neither a boolean nor an enumeration");
    /* [ext:clang_bit_int]: bytes are swapped in pairs, so a _BitInt has a
       multiple of 16 bits (or one byte, or one bit).  Clang sees only a type
       written so, not through an alias: a slip of its own, not followed */
    if (builtin.id == BuiltinId::Bswapg && of->is_integral() &&
        is_bit_int(of->fundamental_type())) {
        uint32_t width = context.width(of->representation());
        bool swaps = width == 1 || width == 8 || width % 16 == 0;
        /* (clang does not ask of a template's: said unless an error, a
           failed static assertion before it, has been) */
        if (!swaps && context.instantiation_depth && context.errors())
            return Failed{Failure::Diagnosed};
        if (!swaps)
            return context.ill_formed(
                place, "ext:clang_bit_int",
                "_BitInt type '{}' ({} bits) must be a multiple of 16 bits "
                "for byte swapping",
                *of, width);
    }
    parameters.append(*of);
    switch (builtin.id) {
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight: {
        auto count = converted_integer(1, false);
        if (!count)
            return count.failure();
        parameters.append(*count);
        return *of;
    }
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
    case BuiltinId::StdcBitCeil:
    case BuiltinId::StdcBitFloor:
        return *of;
    case BuiltinId::StdcHasSingleBit:
        return Type::fundamental(FundamentalType::Bool);
    default:
        return Type::fundamental(FundamentalType::UnsignedInt);
    }
}

/* __builtin_isnan and the others of one floating-point value, unpromoted;
   __builtin_isfpclass's second argument is the classes asked for,
   __builtin_fpclassify's first five the answers */
Analysed<Type> BuiltinSignatures::classification()
{
    Type answer = Type::fundamental(FundamentalType::Int);
    uint32_t value = 0;
    if (builtin.id == BuiltinId::FpClassify)
        for (; value < 5; value++) {
            if (!passed(value).is_integral() &&
                !passed(value).is_unscoped_enumeration())
                return wrong(value, "an integer");
            parameters.append(answer);
        }
    auto of = floating(value);
    if (!of)
        return of.failure();
    parameters.append(*of);
    if (builtin.id == BuiltinId::IsFpClass) {
        /* (a value-dependent one is looked at at instantiation) */
        if (!arguments[1].is_value_dependent()) {
            auto classes = constant(1);
            if (!classes)
                return classes.failure();
            if (*classes > 0x3ff)
                return wrong(1, "a value from 0 to 1023");
        }
        parameters.append(answer);
    }
    return answer;
}

/* C11's isgreater, isless and the like (7.12.14): the operands converted
   to their common floating-point type */
Analysed<Type> BuiltinSignatures::comparison()
{
    static constexpr std::array ranks = {
        FundamentalType::Float128, FundamentalType::LongDouble,
        FundamentalType::Double,   FundamentalType::Float,
        FundamentalType::Float16,  FundamentalType::Bfloat16};
    Type left = passed(0);
    Type right = passed(1);
    for (uint32_t i = 0; i < 2; i++)
        if (!passed(i).is_arithmetic())
            return wrong(i, "an arithmetic value");
    for (FundamentalType rank : ranks) {
        Type common = Type::fundamental(rank);
        if (left != common && right != common)
            continue;
        parameters.append(common);
        parameters.append(common);
        return Type::fundamental(FundamentalType::Int);
    }
    if (left.is_floating_point() || right.is_floating_point())
        return not_yet("a comparison of this floating-point type");
    return wrong(0, "of floating-point type, or the second");
}

/* __builtin_align_up(x, alignment), __builtin_align_down and
   __builtin_is_aligned: x an integer or a pointer to an object, the
   alignment a power of two */
Analysed<Type> BuiltinSignatures::alignment()
{
    Type of = passed(0);
    auto pointer = of.as_pointer();
    if (pointer) {
        if (pointer->pointee().as_function_type())
            return wrong(0, "an integer or a pointer to an object");
    } else {
        if (!of.is_integral() || is_bool(of))
            return wrong(0, "an integer or a pointer to an object");
    }
    Type alignment = passed(1);
    if (!alignment.is_integral() || is_bool(alignment))
        return wrong(1, "an integer");
    Expression written = arguments[1];
    if (!written.is_prvalue())
        written = new (context) LvalueToRvalue{written};
    ConstantExpressionRules rules(context);
    auto value =
        rules.evaluate(written, ConstantExpressionRules::Report::Nothing);
    if (!value)
        return value.failure();
    if (*value) {
        FundamentalType which = alignment.representation();
        common::Int128 number = context.integer_of(**value, which);
        auto bits = static_cast<common::UInt128>(number);
        uint64_t width = context.layout(of)->size * 8;
        if (bits == 0 || (context.is_signed(which) && number < 1))
            return context.ill_formed(place, "expr.call",
                                      "requested alignment must be 1 or "
                                      "greater");
        if (bits > common::UInt128{1} << (width - 1))
            return context.ill_formed(place, "expr.call",
                                      "requested alignment is too big");
        if (bits & (bits - 1))
            return context.ill_formed(place, "expr.call",
                                      "requested alignment is not a power of "
                                      "2");
    }
    parameters.append(of);
    parameters.append(alignment);
    if (builtin.id == BuiltinId::IsAligned)
        return Type::fundamental(FundamentalType::Bool);
    return of;
}

/* void *__builtin_assume_aligned(const void *, constant size_t, size_t
   offset): GCC's "Other Builtins" */
Analysed<Type> BuiltinSignatures::assume_aligned()
{
    const char *wanted = "a pointer to an object";
    auto object = pointee(0, wanted);
    if (!object)
        return object.failure();
    if (object->as_function_type())
        return wrong(0, wanted);
    /* (a value-dependent one is looked at at instantiation) */
    if (!arguments[1].is_value_dependent()) {
        auto alignment = constant(1);
        if (!alignment)
            return alignment.failure();
        if (!std::has_single_bit(*alignment))
            return context.ill_formed(
                place, "expr.call", "requested alignment is not a power of 2");
    }
    Type any = Type::fundamental(FundamentalType::Void)
                   .qualified({.const_ = true, .volatile_ = true});
    parameters.append(context.pointer_to(any));
    Type size = Type::fundamental(context.size_type());
    for (uint32_t i = 1; i < arguments.size(); i++)
        parameters.append(size);
    return context.pointer_to(Type::fundamental(FundamentalType::Void));
}

/* `&v`, v a variable of type `type` itself (whatever casts keep it) */
static bool is_address_of_variable(Context &context, Expression e, Type type)
{
    while (e.kind() == ExpressionKind::Conversion ||
           e.kind() == ExpressionKind::LvalueToRvalue)
        e = e.operand();
    if (e.kind() != ExpressionKind::AddressOf ||
        e.operand().kind() != ExpressionKind::Name)
        return false;
    auto variable = e.operand().named().as_variable();
    return variable && !variable->type().as_reference() &&
           context.unqualified(variable->type()) == context.unqualified(type);
}

/* __builtin_launder ([ptr.launder]) and __builtin_clear_padding of a
   pointer to an object */
Analysed<Type> BuiltinSignatures::object_pointer()
{
    const char *wanted = "a pointer to an object";
    auto object = pointee(0, wanted);
    if (!object)
        return object.failure();
    if (builtin.id == BuiltinId::Launder && object->is_void())
        return context.ill_formed(place, "ptr.launder",
                                  "void pointer argument to "
                                  "'__builtin_launder' is not allowed");
    if (builtin.id == BuiltinId::Launder && object->as_function_type())
        return context.ill_formed(place, "ptr.launder",
                                  "function pointer argument to "
                                  "'__builtin_launder' is not allowed");
    if (object->is_void() || object->as_function_type())
        return wrong(0, wanted);
    /* [ptr.launder]/2: "T is neither a function type nor cv void", and
       clang asks for a complete one */
    Type element = object->element_type();
    if (auto of = element.as_class()) {
        auto completed = TemplateRules(context).complete(*of);
        if (!completed)
            return completed.failure();
    }
    if (!element.is_complete())
        return wrong(0, "a pointer to an object of complete type");
    Type pointer = context.pointer_to(*object);
    parameters.append(pointer);
    if (builtin.id == BuiltinId::Launder)
        return pointer;
    if (object->is_const())
        return wrong(0, "a pointer to a non-const object");
    if (auto of = element.as_class()) {
        if (of->has_flexible_array_member())
            return wrong(0, "a pointer to a class without a flexible array "
                            "member");
        /* [impl.clang]: of a class that is not trivially copyable, only a
           whole object a variable is */
        if (!SpecialMemberRules(context).is_trivially_copyable(*of) &&
            !is_address_of_variable(context, arguments[0], *object))
            return wrong(0, "a pointer to a trivially-copyable type");
    }
    return Type::fundamental(FundamentalType::Void);
}

/* bool __builtin_is_within_lifetime(pointer), [impl.clang]: P2641R4's
   std::is_within_lifetime, a consteval function */
Analysed<Type> BuiltinSignatures::lifetime_query()
{
    const char *refused = "";
    auto pointer = passed(0).as_pointer();
    if (!pointer)
        refused = "non-pointer argument to '{}' is not allowed";
    else if (pointer->pointee().as_function_type())
        refused = "function pointer argument to '{}' is not allowed";
    else if (pointer->pointee().is_variably_sized())
        refused = "variable length arrays are not supported in '{}'";
    if (*refused)
        return context.ill_formed(place, "expr.call", refused,
                                  builtin.spelling);
    parameters.append(passed(0));
    return Type::fundamental(FundamentalType::Bool);
}

/* void *__builtin_trivially_relocate(to, from, count): pointers to one
   object type, trivially relocatable */
Analysed<Type> BuiltinSignatures::relocation()
{
    const char *wanted = "a pointer to an object";
    auto to = pointee(0, wanted);
    if (!to)
        return to.failure();
    auto from = pointee(1, wanted);
    if (!from)
        return from.failure();
    if (to->is_const() || from->is_const())
        return wrong(0, "a pointer to a non-const object");
    if (!(to->unqualified() == from->unqualified()))
        return wrong(1, "a pointer to the first's type");
    Type element = to->element_type();
    if (auto of = element.as_class()) {
        auto completed = TemplateRules(context).complete(*of);
        if (!completed)
            return completed.failure();
        /* (clang's test of a trivially relocatable class is of its
           special members; a class it could not copy refuses) */
        if (of->has_nontrivial_copy() || of->has_nontrivial_destructor())
            return not_yet("relocating a class that is not trivially "
                           "copyable");
    }
    if (!element.is_complete())
        return wrong(0, "a pointer to an object of complete type");
    parameters.append(context.pointer_to(*to));
    parameters.append(context.pointer_to(*from));
    parameters.append(Type::fundamental(context.size_type()));
    return context.pointer_to(Type::fundamental(FundamentalType::Void));
}

/* const void *__builtin_get_vtable_pointer(p): p points to a polymorphic
   class */
Analysed<Type> BuiltinSignatures::virtual_table_pointer()
{
    const char *wanted = "a pointer to a polymorphic class";
    auto object = pointee(0, wanted);
    if (!object)
        return object.failure();
    auto of = object->as_class();
    if (!of)
        return wrong(0, wanted);
    auto completed = TemplateRules(context).complete(*of);
    if (!completed)
        return completed.failure();
    if (!object->is_complete() || !of->is_polymorphic())
        return wrong(0, wanted);
    parameters.append(context.pointer_to(*object));
    return context.pointer_to(
        Type::fundamental(FundamentalType::Void).qualified({.const_ = true}));
}

/* [cstdarg.syn]: va_start(ap, last), va_end(ap) and va_copy(to, from) */
Analysed<Type> BuiltinSignatures::argument_list()
{
    uint32_t lists = 1;
    if (builtin.id == BuiltinId::VaCopy)
        lists = 2;
    if (builtin.id == BuiltinId::VaStart) {
        auto in = context.enclosing_function();
        if (!in)
            return not_yet("va_start outside a function");
        if (!in->definition_parameters().variadic())
            return context.ill_formed(place, "cstdarg.syn",
                                      "'va_start' used in function with fixed "
                                      "args");
    }
    auto taken = argument_lists(lists);
    if (!taken)
        return taken.failure();
    /* (C++20's second operand names the last parameter, [cstdarg.syn]/1:
       of any type, and not evaluated) */
    return Type::fundamental(FundamentalType::Void);
}

Checked BuiltinSignatures::argument_lists(uint32_t lists)
{
    Type list = context.builtin_va_list(place);
    /* (an array list, x86-64's, is a parameter's pointer to its element
       too; another is taken by reference) */
    auto array = list.as_array();
    for (uint32_t i = 0; i < lists; i++) {
        Type given = arguments[i].type();
        bool from = i == 1;
        Type wanted = list;
        if (array) {
            wanted = context.pointer_to(array->element());
            given = passed(i);
        }
        if (from && !array)
            given = given.unqualified();
        if (given != wanted || (!array && arguments[i].is_prvalue()))
            return wrong(i, "a va_list");
        if (!array)
            wanted = context.reference_to(wanted, true);
        parameters.append(wanted);
    }
    return done;
}

Analysed<Type> BuiltinSignatures::signature()
{
    for (Expression argument : arguments) {
        if (argument.is_type_dependent() || argument.type().is_dependent())
            return not_yet("a builtin of an argument of dependent type");
    }
    switch (builtin.id) {
    case BuiltinId::AddOverflow:
    case BuiltinId::SubOverflow:
    case BuiltinId::MulOverflow:
        return overflow();
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
    case BuiltinId::Popcountg:
        return bit_count();
    case BuiltinId::IsNan:
    case BuiltinId::IsInf:
    case BuiltinId::IsFinite:
    case BuiltinId::IsNormal:
    case BuiltinId::IsSubnormal:
    case BuiltinId::IsZero:
    case BuiltinId::IsSignaling:
    case BuiltinId::IsInfSign:
    case BuiltinId::Signbit:
    case BuiltinId::IsFpClass:
    case BuiltinId::FpClassify:
        return classification();
    case BuiltinId::IsGreater:
    case BuiltinId::IsGreaterEqual:
    case BuiltinId::IsLess:
    case BuiltinId::IsLessEqual:
    case BuiltinId::IsLessGreater:
    case BuiltinId::IsUnordered:
        return comparison();
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
        return alignment();
    case BuiltinId::AssumeAligned:
        return assume_aligned();
    case BuiltinId::Launder:
    case BuiltinId::ClearPadding:
        return object_pointer();
    case BuiltinId::GetVtablePointer:
        return virtual_table_pointer();
    case BuiltinId::TriviallyRelocate:
        return relocation();
    case BuiltinId::IsWithinLifetime:
        return lifetime_query();
    case BuiltinId::VaStart:
    case BuiltinId::VaEnd:
    case BuiltinId::VaCopy:
        return argument_list();
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
    case BuiltinId::StdcBitCeil:
    case BuiltinId::StdcBitFloor:
    case BuiltinId::StdcBitWidth:
    case BuiltinId::StdcCountOnes:
    case BuiltinId::StdcCountZeros:
    case BuiltinId::StdcFirstLeadingOne:
    case BuiltinId::StdcFirstLeadingZero:
    case BuiltinId::StdcFirstTrailingOne:
    case BuiltinId::StdcFirstTrailingZero:
    case BuiltinId::StdcHasSingleBit:
    case BuiltinId::StdcLeadingOnes:
    case BuiltinId::StdcLeadingZeros:
    case BuiltinId::StdcTrailingOnes:
    case BuiltinId::StdcTrailingZeros:
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight:
        return bit_function();
    default:
        return atomic();
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
