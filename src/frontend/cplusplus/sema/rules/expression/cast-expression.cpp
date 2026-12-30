/*
 * cast-expression.cpp: [expr.cast] Explicit type conversion (cast
 * notation), [expr.type.conv] (functional notation) and the named casts
 * of [expr.static.cast], [expr.reinterpret.cast], [expr.const.cast] and
 * [expr.dynamic.cast].  A cast whose types sema has no model of yet is
 * refused where it stands.
 *
 *     cast-expression:
 *         unary-expression
 *         ( type-id ) cast-expression
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_overload;
import :rules_template;
import :context;
import :rules_conversion;
import :rules_declaration;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

/* the rule a conversion none of the casts in `kinds` performs breaks, in
   clang's words: a named cast's "No other conversion" sentence
   ([expr.static.cast]/5, [expr.reinterpret.cast]/1) */
Failed ExpressionRules::no_cast(Location at, WrittenCast kinds,
                                Expression operand, Type to)
{
    if (kinds == WrittenCast::Static)
        return context.ill_formed(at, "expr.static.cast",
                                  "static_cast from '{}' to '{}' is not "
                                  "allowed",
                                  operand.type(), to);
    if (kinds == WrittenCast::Reinterpret)
        return context.ill_formed(at, "expr.reinterpret.cast",
                                  "reinterpret_cast from '{}' to '{}' is not "
                                  "allowed",
                                  operand.type(), to);
    if (kinds == WrittenCast::Const)
        return context.ill_formed(at, "expr.const.cast",
                                  "const_cast from '{}' to '{}' is not "
                                  "allowed",
                                  operand.type(), to);
    return context.ill_formed(at, "expr.cast",
                              "{} from '{}' to '{}' is not allowed",
                              cast_spelling(kinds), operand.type(), to);
}

/* the conversion a static_cast of a value of enumeration type, or to one,
   performs (none: it has none) */
Analysed<Optional<ConversionKind>>
ExpressionRules::enumeration_cast(Expression value, Type result)
{
    Type from = value.type().unqualified();
    if (from == result)
        return Optional<ConversionKind>(ConversionKind::Identity);
    /* [expr.static.cast]/10: "A value of integral or enumeration type can
       be explicitly converted to a complete enumeration type.  If the
       enumeration type has a fixed underlying type, the value is first
       converted to that type by integral conversion, if necessary, and
       then to the enumeration type."; "A value of floating-point type can
       also be explicitly converted to an enumeration type." */
    if (result.is_enumeration()) {
        /* (to a bool underlying type the conversion is [conv.bool]'s:
           nonzero is true) */
        if (result.representation() == FundamentalType::Bool &&
            (from.is_integral() || from.is_enumeration() ||
             from.is_floating_point()))
            return Optional<ConversionKind>(ConversionKind::Boolean);
        if (from.is_integral() || from.is_enumeration())
            return Optional<ConversionKind>(ConversionKind::Integral);
        if (from.is_floating_point())
            return Optional<ConversionKind>(ConversionKind::FloatingIntegral);
        return Optional<ConversionKind>();
    }
    /* [expr.static.cast]/4: an unscoped enumeration's implicit
       conversions ([conv.prom], [conv.integral], [conv.bool],
       [conv.fpint]) */
    if (from.is_unscoped_enumeration()) {
        auto classified = ConversionRules(context).classify(value, result);
        if (!classified)
            return classified.failure();
        if (!*classified)
            return Optional<ConversionKind>();
        return Optional<ConversionKind>((*classified)->operation);
    }
    /* /9: "A value of a scoped enumeration type can be explicitly
       converted to an integral type; the result is the same as that of
       converting to the enumeration's underlying type and then to the
       destination type.  A value of a scoped enumeration type can also be
       explicitly converted to a floating-point type" */
    if (result.fundamental_type() == FundamentalType::Bool &&
        result.is_integral())
        return Optional<ConversionKind>(ConversionKind::Boolean);
    if (result.is_integral())
        return Optional<ConversionKind>(ConversionKind::Integral);
    if (result.is_floating_point())
        return Optional<ConversionKind>(ConversionKind::FloatingIntegral);
    return Optional<ConversionKind>();
}

/* [over.over]/1.6: the target is "an explicit type conversion", which names
   [expr.type.conv], [expr.static.cast] and [expr.cast]: a reinterpret_cast's
   operand is chosen without one (/3: a template-id of one function) */
Analysed<Expression> ExpressionRules::overloaded_operand(Location at, Type to,
                                                         Expression set,
                                                         WrittenCast kinds)
{
    OverloadedAddress addresses(context);
    bool function = OverloadedAddress::function_of(to).has_value();
    if (!function && !to.has_placeholder()) {
        auto only = addresses.only_addressable(set);
        if (!only || only->kind() != ExpressionKind::OverloadSet)
            return only;
    }
    /* [impl.clang]: the notation's reinterpret_cast too takes the one function
       that has an address, of whatever type */
    if (kinds == WrittenCast::Notation && function) {
        auto matching = addresses.chosen(set, to);
        if (!matching)
            return matching.failure();
        if (*matching)
            return **matching;
        auto only = addresses.only_addressable(set);
        if (!only || only->kind() != ExpressionKind::OverloadSet)
            return only;
    }
    if (kinds != WrittenCast::Reinterpret)
        return addresses.resolved(set, to);
    auto alone = addresses.alone(set);
    if (alone && alone->kind() == ExpressionKind::OverloadSet)
        alone = addresses.only_addressable(set);
    if (!alone || alone->kind() != ExpressionKind::OverloadSet)
        return alone;
    Failed failed = context.ill_formed(at, "over.over",
                                       "reinterpret_cast cannot resolve "
                                       "overloaded function '{}' to type '{}'",
                                       set.unresolved_name(), to);
    for (uint32_t i = set.overload_count(); i > 0; i--)
        context.note(set.overload(i - 1).where(), "candidate function");
    return failed;
}

/* [ext:gnu_complex]: a static_cast, or the cast notation as one, converts
   to, from and between complex types; its real part is the value of a
   complex type cast to a real one */
Analysed<Expression> ExpressionRules::complex_cast(Location at, Type to,
                                                   Expression value,
                                                   WrittenCast kinds)
{
    Type from = value.type().unqualified();
    Type result = to.unqualified();
    if (!cast_by_static(kinds))
        return no_cast(at, kinds, value, to);
    ConversionRules conversions(context);
    Optional<ConversionKind> kind = ConversionKind::Identity;
    if (from != result)
        kind = conversions.complex_kind(from, result);
    if (!kind)
        return no_cast(at, kinds, value, to);
    if (*kind == ConversionKind::RealToComplex) {
        auto part = conversions.arithmetic(value, result.as_complex()->part());
        if (!part)
            return part.failure();
        value = **part;
    }
    if (*kind == ConversionKind::ComplexToReal) {
        Type part = from.as_complex()->part().unqualified();
        if (part != result) {
            value = Expression(new (context) ConversionExpression(
                value, part, ConversionKind::ComplexToReal));
            auto classified = conversions.classify(value, result);
            if (!classified)
                return classified.failure();
            if (!*classified)
                return no_cast(at, kinds, value, to);
            kind = (*classified)->operation;
        }
    }
    return Expression(
        new (context) ConversionExpression(at, value, result, *kind, kinds));
}

/* [temp.dep]/3: a cast between pointers or to a reference of classes one of
   which is the current instantiation, which a dependent base, or a class with
   one of its specializations as a base, may relate to the other: related or
   not in each specialization */
bool ExpressionRules::related_at_instantiation(Expression operand, Type to)
{
    Type source = operand.type();
    Optional<Class> from, target;
    if (auto reference = to.as_reference()) {
        from = source.as_class();
        target = reference->referred().as_class();
    } else if (auto pointer = to.as_pointer()) {
        if (auto held = source.as_pointer())
            from = held->pointee().as_class();
        target = pointer->pointee().as_class();
    }
    if (!from || !target || *from == *target || from->derives_from(*target) ||
        target->derives_from(*from))
        return false;
    return from->is_pattern() || target->is_pattern();
}

/* [dcl.enum]/6: an enumeration whose underlying type is not fixed is
   incomplete before "the closing } of its enum-specifier" */
Checked ExpressionRules::enumeration_complete(Location at, Type type)
{
    auto enumeration = type.as_enumeration();
    if (!enumeration || type.is_complete())
        return done;
    Failed failed =
        context.ill_formed(at, "dcl.enum", "'{}' is an incomplete type", type);
    context.note(Declaration(*enumeration).where(),
                 "definition of '{}' is not complete until the closing '}'",
                 type);
    return failed;
}

/* [expr.static.cast]/4 Note 2: an array is direct-initialized from the
   operand ([dcl.init.aggr]) */
Analysed<Expression> ExpressionRules::array_cast(Location at, Type to,
                                                 Expression operand,
                                                 WrittenCast kinds)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary, .place = at});
    ScratchFrame<Expression> values(context.scratch);
    /* [impl.clang]: not from a string literal */
    if (operand.type().as_array()) {
        auto decayed = initialization.pointer_value(operand);
        if (!decayed)
            return decayed.failure();
        operand = *decayed;
    }
    values.append(operand);
    /* (the trap ends before no_cast's error, which is reported) */
    {
        Diagnostics::Trap trap(context);
        auto made = initialization.direct_initialize(to, at, values);
        if (made || made.failure().why != Failure::Diagnosed)
            return made;
        trap.answered();
    }
    return no_cast(at, kinds, operand, to);
}

/* [expr.static.cast]/4: by a conversion function ([class.conv.fct]) */
Analysed<Expression> ExpressionRules::cast_from_class(Location at, Type to,
                                                      Expression operand,
                                                      WrittenCast kinds)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = {},
                  .place = at});
    initialization.direct = true;
    auto converted = initialization.converted_if_viable(to, operand);
    if (!converted)
        return converted.failure();
    if (!*converted && operand.type().as_class()->has_conversion_function())
        return context.ill_formed(at, "expr.static.cast",
                                  "no matching conversion for {} from '{}' to "
                                  "'{}'",
                                  cast_spelling(kinds), operand.type(), to);
    if (!*converted)
        return context.ill_formed(at, "expr.static.cast",
                                  "cannot convert '{}' to '{}' without a "
                                  "conversion operator",
                                  operand.type(), to);
    return **converted;
}

/* [expr.reinterpret.cast]/4: "A value of type std::nullptr_t can be
   converted to an integral type; the conversion has the same meaning
   and validity as a conversion of (void*)0 to the integral type"; /9:
   to no pointer type */
Analysed<Expression> ExpressionRules::null_pointer_cast(Location at, Type to,
                                                        Expression value,
                                                        WrittenCast kinds)
{
    Type result = to.unqualified();
    if (!result.is_integral())
        return no_cast(at, kinds, value, to);
    /* [conv.bool]/1 note, [dcl.init]/17.8: "if the initialization is
       direct-initialization, the source type is std::nullptr_t, and the
       destination type is bool, the initial value of the object being
       initialized is false" */
    if (cast_by_static(kinds) &&
        result == Type::fundamental(FundamentalType::Bool))
        return new (context) ConversionExpression(
            at,
            new (context) ConversionExpression(
                value, pointer_type(Type::fundamental(FundamentalType::Void)),
                ConversionKind::NullPointer),
            result, ConversionKind::Boolean, kinds);
    Expression address = new (context) ConversionExpression(
        value, pointer_type(Type::fundamental(FundamentalType::Void)),
        ConversionKind::NullPointer);
    /* ([impl.clang]: too small a type is an error with -fms-extensions too) */
    if (context.layout(result)->size < context.pointer_layout().size)
        return loses_information(at, to);
    return pointer_integer_cast(at, to, address, kinds);
}

/* [expr.cast]/4: to a type that is no class, array, function or reference, from an
   operand of no class */
Analysed<Expression> ExpressionRules::scalar_cast(Location at, Type to,
                                                  Expression operand,
                                                  WrittenCast kinds)
{
    bool by_static = cast_by_static(kinds);
    InitializationRules initialization(context);
    auto value = initialization.pointer_value(operand);
    if (!value)
        return value.failure();
    Type from = value->type().unqualified();
    Type result = to.unqualified();
    /* [ext:clang_blocks]: to a pointer to void, as implicitly */
    if (auto pointer = result.as_pointer();
        pointer && from.as_block_pointer() && pointer->pointee().is_void() &&
        kinds != WrittenCast::Const && kinds != WrittenCast::Reinterpret)
        return new (context) ConversionExpression(
            at, *value, result, ConversionKind::PointerToVoid, kinds);
    if ((from.as_block_pointer() || result.as_block_pointer()) &&
        !(from == result))
        return context.not_yet(at, "ext:clang_blocks",
                               "a cast of a block pointer");
    if (from.as_vector() || result.as_vector())
        return vector_cast(at, to, *value, kinds);
    if (from.as_complex() && result.as_atomic())
        return context.not_yet(at, "ext:clang_atomic",
                               "a cast of this kind to an _Atomic type");
    if ((from.as_complex() || result.as_complex()) && !result.is_enumeration())
        return complex_cast(at, to, *value, kinds);
    /* [expr.reinterpret.cast]/2: "An expression of integral,
       enumeration, pointer, or pointer-to-member type can be explicitly
       converted to its own type; such a cast yields the value of its
       operand." */
    if (kinds == WrittenCast::Reinterpret && from == result &&
        (from.is_integral() || from.is_enumeration() || from.as_pointer()))
        return new (context) ConversionExpression(
            at, *value, result, ConversionKind::Identity, kinds);
    if (kinds == WrittenCast::Const && !from.as_pointer() &&
        !from.as_member_pointer())
        return no_cast(at, kinds, *value, to);
    if (result.is_enumeration() ||
        (from.is_enumeration() && !result.as_pointer())) {
        auto kind = enumeration_cast(*value, result);
        if (!kind)
            return kind.failure();
        if (!*kind || !by_static)
            return no_cast(at, kinds, *value, to);
        return new (context)
            ConversionExpression(at, *value, result, **kind, kinds);
    }
    /* [expr.static.cast]/4 by [conv]: the standard conversions of
       arithmetic types, and a pointer to bool ([conv.bool]) */
    if (result.is_arithmetic() &&
        (from.is_arithmetic() ||
         ((from.as_pointer() || from.as_member_pointer()) &&
          result.fundamental_type() == FundamentalType::Bool))) {
        if (!by_static)
            return no_cast(at, kinds, *value, to);
        /* (classified first: the cast's conversion is the one record) */
        auto classified = ConversionRules(context).classify(*value, result);
        if (!classified)
            return classified.failure();
        if (!*classified)
            return no_cast(at, kinds, *value, to);
        return new (context) ConversionExpression(
            at, *value, result, (*classified)->operation, kinds);
    }
    if (result.as_member_pointer())
        return member_pointer_cast(at, result, *value, kinds);
    if (from.as_member_pointer())
        return no_cast(at, kinds, *value, to);
    /* [expr.static.cast]/4: a null pointer constant converts implicitly
       to a pointer ([conv.ptr]/1) */
    if (result.as_pointer() && by_static && value->is_null_pointer_constant())
        return new (context) ConversionExpression(
            at, *value, result, ConversionKind::NullPointer, kinds);
    if (from.fundamental_type() == FundamentalType::StdNullptrT &&
        (result.as_pointer() || result.is_arithmetic()))
        return null_pointer_cast(at, to, *value, kinds);
    /* [expr.static.cast]: no conversion of an arithmetic value other
       than a null pointer constant to a pointer; [expr.reinterpret.cast]/5
       converts an integer, never a floating-point value ([impl.clang]'s
       message names the pointer type) */
    if (result.as_pointer() && from.is_arithmetic() &&
        (kinds == WrittenCast::Static || from.is_floating_point())) {
        if (kinds == WrittenCast::Reinterpret)
            return no_cast(at, kinds, *value, to);
        return context.ill_formed(at, "expr.static.cast",
                                  "cannot cast from type '{}' to pointer "
                                  "type '{}'",
                                  value->type(), to);
    }
    /* [expr.reinterpret.cast]/4, /5: between a pointer and an integer by
       a reinterpret_cast alone */
    if ((result.as_pointer() &&
         (from.is_integral() || from.is_enumeration())) ||
        (from.as_pointer() && result.is_integral()))
        return pointer_integer_cast(at, to, *value, kinds);
    if (result.as_pointer() && from.as_pointer())
        return pointer_cast(at, to, *value, kinds);
    if (from.as_pointer() && result.is_floating_point())
        return no_cast(at, kinds, *value, to);
    /* [conv.ptr]/1: a null pointer constant to std::nullptr_t */
    if (result.fundamental_type() == FundamentalType::StdNullptrT) {
        if (!by_static)
            return no_cast(at, kinds, *value, to);
        return initialization.copy_initialize(result, *value);
    }
    /* [impl.clang]: an _Atomic prvalue converts to nothing; [basic.types]:
       nor does one of type void, but to void */
    if (from.is_externref() && from == result && by_static)
        return *value;
    if (from.as_atomic() || from.is_void() || from.is_externref() ||
        result.is_externref())
        return no_cast(at, kinds, *value, to);
    return context.not_yet(at, "expr.cast",
                           "a cast to a type that has no rules");
}

/* [expr.cast]/4: "The conversions performed by" a static_cast or a
   reinterpret_cast (each alone, or followed by a const_cast) "can be
   performed using the cast notation"; `kinds` says which a cast may
   perform */
Analysed<Expression> ExpressionRules::explicit_conversion(Location at, Type to,
                                                          Expression operand,
                                                          WrittenCast kinds)
{
    /* [temp.dep.expr]/3: a cast to a dependent type, or of a
       type-dependent operand, is made at instantiation */
    /* ([temp.dep]/3: a dependent base or a conversion function of the
       current instantiation may convert it) */
    if (to.is_dependent() || operand.is_type_dependent() ||
        (converts_at_instantiation(operand.type(), to) && !to.is_void()) ||
        (cast_by_static(kinds) && related_at_instantiation(operand, to))) {
        return made_dependent(at, DependentForm::Cast,
                              static_cast<uint8_t>(kinds),
                              CheckedSpan<const Expression>(&operand, 1), to);
    }
    /* [ext:microsoft_calling_convention]: only an integer becomes one here
       (operand_of_cast has the way back) */
    if (context.involves_narrow_pointer(to) && !operand.type().is_integral())
        return narrow_pointer(context, at);
    if (Checked complete = enumeration_complete(at, to); !complete)
        return complete.failure();
    LambdaEscapes(context).converted(at, operand.type(), to);
    if (kinds == WrittenCast::Dynamic)
        return dynamic_cast_value(at, to, operand);
    /* [over.over]/1: the target can be "an explicit type conversion" */
    if (OverloadedAddress::to_resolve(operand, to)) {
        auto chosen = overloaded_operand(at, to, operand, kinds);
        if (!chosen)
            return chosen.failure();
        operand = *chosen;
    }
    bool by_static = cast_by_static(kinds);
    if (auto reference = to.as_reference())
        return reference_cast(at, *reference, operand, kinds);
    /* [expr.const.cast]/1, /3, /9 (clang's words) */
    if (kinds == WrittenCast::Const) {
        auto pointer = to.as_pointer();
        auto member = to.as_member_pointer();
        if ((!pointer || pointer->pointee().as_function_type()) &&
            (!member || member->to_function()))
            return context.ill_formed(
                at, "expr.const.cast",
                "const_cast to '{}', which is not a reference, "
                "pointer-to-object, or pointer-to-data-member",
                to);
    }
    /* [expr.static.cast]/6: "Any expression can be explicitly converted
       to type cv void, in which case it becomes a discarded-value
       expression." */
    if (to.is_void()) {
        if (!by_static)
            return no_cast(at, kinds, operand, to);
        if (Checked used = not_member_function(operand); !used)
            return used.failure();
        auto value = discarded(operand);
        if (!value)
            return value.failure();
        return new (context) ConversionExpression(
            at, *value, to.unqualified(), ConversionKind::ToVoid, kinds);
    }
    if (to.as_array() && by_static)
        return array_cast(at, to, operand, kinds);
    if (to.as_array() || to.as_function_type())
        return no_cast(at, kinds, operand, to);
    if (auto c = to.as_class()) {
        if (!by_static)
            return no_cast(at, kinds, operand, to);
        return class_cast(at, to, *c, operand, kinds);
    }
    /* [impl.clang]: an _Atomic class is initialized from its value, which
       a C-style cast converts to as static_cast does */
    if (to.as_atomic() && to.atomic_value().as_class()) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Temporary,
                      .written = {},
                      .place = at});
        initialization.direct = true;
        return initialization.copy_initialize(to, operand);
    }
    if (operand.type().as_class()) {
        if (!by_static)
            return no_cast(at, kinds, operand, to);
        return cast_from_class(at, to, operand, kinds);
    }
    return scalar_cast(at, to, operand, kinds);
}

/* [expr.static.cast]/4: "An expression E can be explicitly converted to a
   type T ... if overload resolution for a direct-initialization of an
   object or reference of type T from E would find at least one viable
   function": T t(E); of the class `c` */
Analysed<Expression> ExpressionRules::class_cast(Location at, Type to, Class c,
                                                 Expression operand,
                                                 WrittenCast kinds)
{
    if (Checked made = TemplateRules(context).complete(to); !made)
        return made.failure();
    if (!to.is_complete()) {
        Failed failed = context.ill_formed(at, "expr.static.cast",
                                           "'{}' is an incomplete type", to);
        context.note(c.where(), "forward declaration of '{}'", Declaration(c));
        return failed;
    }
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(operand);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .place = at,
                  .cast = cast_spelling(kinds)});
    initialization.direct = true;
    /* (a prvalue of class type keeps the cv-qualifiers written,
       [expr.type]/2) */
    auto made = initialization.of_type(
        initialization.construct({}, at, c, arguments), to);
    if (made)
        context.constructed(*made, kinds, arguments.span());
    return made;
}

/* [ext:clang_vla]: `made` after the bounds its type-id wrote */
Analysed<Expression> ExpressionRules::with_bounds(Optional<Expression> bounds,
                                                  Analysed<Expression> made)
{
    if (!made || !bounds)
        return made;
    return context.after_bounds(bounds, *made);
}

/* [expr.cast]/1: "The result of the expression (T) cast-expression is of
   type T" */
Analysed<Expression> ExpressionRules::cast_notation(CastNotation written)
{
    auto cast = written.cast();
    auto made = written_cast(written, cast.type(), cast.operand(),
                             WrittenCast::Notation);
    /* [impl.clang]: to any type but cv void, and not of a macro of a system
       header (MAP_FAILED) */
    Location at = context.location(SyntaxElement(written));
    if (made && !made->type().is_void() && !context.in_system_macro(at))
        context.optional_warning(at, "old-style-cast", "use of old-style cast");
    return made;
}

Analysed<Expression> ExpressionRules::written_cast(SyntaxElement at,
                                                   SyntaxElement type_id,
                                                   SyntaxElement written,
                                                   WrittenCast kinds)
{
    /* [ext:clang_vla]: the type-id's bounds are evaluated with the cast */
    BoundsCollector bounds(context);
    AliasAlignment named;
    auto to = [&] {
        /* [temp.res]/5: a named cast's type-id alone, not the operand */
        Restore<bool> implied(context.typename_implied,
                              context.typename_implied ||
                                  kinds != WrittenCast::Notation);
        return DeclarationRules(context).type_id(type_id, false, named);
    }();
    if (to && named && !own_alignment(context, to->without_reference(), named))
        context.carry_alignment(to->without_reference(),
                                Context::Carried::Cast);
    if (!to)
        return also(to.failure(), written);
    Optional<Expression> written_bounds =
        bounds.take(context.location(type_id));
    auto operand = operand_of_cast(written, *to);
    if (!operand)
        return operand.failure();
    return with_bounds(written_bounds,
                       explicit_conversion(at, *to, *operand, kinds));
}

/* [expr.static.cast]/1: "The result of the expression static_cast<T>(v)
   is the result of converting the expression v to type T"; and
   [expr.reinterpret.cast]/1's */
Analysed<Expression>
ExpressionRules::named_cast(PostfixOperation at,
                            PostfixOperationNamedCast written)
{
    SyntaxElement keyword = written.keyword();
    WrittenCast kinds = WrittenCast::Static;
    if (keyword.is(StandardKeyword::ReinterpretCast))
        kinds = WrittenCast::Reinterpret;
    else if (keyword.is(StandardKeyword::ConstCast))
        kinds = WrittenCast::Const;
    else if (keyword.is(StandardKeyword::DynamicCast))
        kinds = WrittenCast::Dynamic;
    return written_cast(at, written.type_id(), written.operand(), kinds);
}

namespace
{

/* [basic.def.odr]/7: a function named by a discarded-value expression, the
   whole of it or what a conditional or a comma gives, is odr-used */
Checked use_discarded(Context &context, Expression e)
{
    if (context.in_template())
        return done;
    if (e.kind() == ExpressionKind::Conditional) {
        if (Checked used = use_discarded(context, e.if_true()); !used)
            return used;
        return use_discarded(context, e.if_false());
    }
    if (e.kind() == ExpressionKind::Comma)
        return use_discarded(context, e.right());
    if (e.kind() == ExpressionKind::Name)
        if (auto function = e.named().as_function())
            return TemplateRules(context).use(*function, e.where());
    return done;
}

/* [expr.context]/2: "it is one of the following": an id-expression,
   subscripting and indirection (a lane of a vector, or an Indirection), class
   member access, a pointer-to-member operation, "conditional expression where
   both the second and the third operands are one of these expressions, or
   comma expression where the right operand is one of these expressions"
   (parentheses are not in the model) */
bool read_when_discarded(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Name:
    case ExpressionKind::VectorElement:
    case ExpressionKind::Indirection:
    case ExpressionKind::Member:
    case ExpressionKind::MemberPointerAccess:
        return true;
    case ExpressionKind::Conditional:
        return read_when_discarded(e.if_true()) &&
               read_when_discarded(e.if_false());
    case ExpressionKind::Comma:
        return read_when_discarded(e.right());
    default:
        return false;
    }
}

} // namespace

/* [expr.context]/2: "The lvalue-to-rvalue conversion is applied if and only
   if the expression is a glvalue of volatile-qualified type and it is one of"
   those (an array is not read: [conv.lval]/1 takes a non-array type;
   [impl.clang]: nor is a class, which it does not copy, nor anything before
   C++11, which has no such rule) */
Analysed<Expression> ExpressionRules::discarded(Expression e)
{
    if (Checked used = use_discarded(context, e); !used)
        return used.failure();
    Type type = e.type();
    if (e.is_prvalue() || !type.is_volatile() || type.is_void() ||
        type.as_array() || type.as_class() || !read_when_discarded(e) ||
        !context.has(LanguageFeature::GeneralizedConstantExpressions))
        return e;
    return InitializationRules(context).pointer_value(e);
}

/* [expr.type.conv]/2: "Otherwise, the expression is a prvalue of the
   specified type whose result object is direct-initialized ([dcl.init])
   with the initializer.": T{...}, list-initialization ([dcl.init.list]) */
Analysed<Expression> ExpressionRules::braced_type_conversion(SyntaxElement at,
                                                             SyntaxElement type,
                                                             SyntaxElement list)
{
    if (type.is(StandardKeyword::Auto))
        return decay_copy(at, list, true);
    auto to = DeclarationRules(context).converted_type(type);
    if (!to)
        return also(to.failure(), list);
    /* [impl.clang] CWG2351, a defect report clang applies: void{} is void() */
    if (to->is_void()) {
        ScratchFrame<Expression> none(context.scratch);
        if (!syntax::is_empty_braces(list))
            return context.ill_formed(at, "expr.type.conv",
                                      "illegal initializer type '{}'", *to);
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Temporary,
                      .written = at,
                      .destination = destination_of(at),
                      .cast = cast_spelling(WrittenCast::Functional)});
        return initialization.of_type(
            initialization.direct_initialize(*to, context.location(at), none),
            *to);
    }
    if (Checked made =
            TemplateRules(context).complete(*to, context.location(at));
        !made)
        return made.failure();
    /* (a member class of a class template may be defined after it,
       [temp.mem.class]/1: each specialization's is asked) */
    if (auto c = to->as_class();
        c && !to->is_complete() && !Declaration(*c).is_pattern()) {
        Failed failed = context.ill_formed(at, "expr.type.conv",
                                           "'{}' is an incomplete type", *to);
        context.note(c->where(), "forward declaration of '{}'",
                     Declaration(*c));
        return failed;
    }
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = at,
                  .destination = destination_of(at)});
    auto clauses = initialization.clause(list);
    if (!clauses)
        return clauses.failure();
    uint32_t count = clauses->operand_count();
    auto made = initialization.of_type(
        initialization.list_initialize(*to, *clauses, false), *to);
    if (made) {
        context.braced(*made, count);
        context.written_as_list(*made, *clauses);
        initialization.written_object(*made);
    }
    /* (T{e} is part of a template's symbol as written) */
    if (made && made->kind() == ExpressionKind::Dependent &&
        made->dependent_form() == DependentForm::Initialize) {
        Expression given = *clauses;
        auto written =
            made_dependent(context.location(at), DependentForm::Construct,
                           static_cast<uint8_t>(DependentConstruct::Braced),
                           CheckedSpan<const Expression>(&given, 1), *to);
        initialization.written_object(written);
        return written;
    }
    if (!made)
        return made.failure();
    return braced_as_written(*made, *to, *clauses);
}

/* T{e} of a scalar T where the expression is part of a symbol: kept around
   what initializes it */
Expression ExpressionRules::braced_as_written(Expression made, Type to,
                                              Expression clauses)
{
    bool scalar = to.is_arithmetic() || to.as_enumeration();
    if (!scalar || !(context.in_template() || context.nesting.condition) ||
        made.kind() == ExpressionKind::Dependent)
        return made;
    /* ([dcl.init.list]/3.8: the enumeration's is the value T(v)) */
    if (to.as_enumeration() && clauses.operand_count() == 1 &&
        clauses.operand(0).type().is_arithmetic() &&
        made.kind() == ExpressionKind::Conversion)
        return {new (context) ConversionExpression(
            made.operand(), to, made.conversion(), WrittenCast::Braced)};
    return {new (context) ConversionExpression(
        made, to, ConversionKind::Identity, WrittenCast::Braced)};
}

/* P0849R8 (C++23's [expr.type.conv]/1): auto(x) and auto{x}, of the type
   deduced for `auto t(x);` */
Analysed<Expression>
ExpressionRules::decay_copy(SyntaxElement at, SyntaxElement list, bool braced)
{
    if (!context.has(LanguageFeature::DecayCopy))
        return context.ill_formed(at, "expr.type.conv",
                                  "'auto' as a functional-style cast is a "
                                  "C++23 extension");
    ScratchFrame<SyntaxElement> arguments(context.scratch);
    if (!braced)
        syntax::expression_list_items(list, &arguments);
    ScratchFrame<Expression> values(context.scratch);
    if (braced) {
        auto clauses = InitializationRules(context).clause(list);
        if (!clauses)
            return clauses.failure();
        for (Expression clause : clauses->operands())
            values.append(clause);
    } else {
        if (Checked analysed = call_arguments(arguments, &values); !analysed)
            return analysed.failure();
    }
    if (values.size() != 1 || values[0].kind() == ExpressionKind::BracedList)
        return context.ill_formed(at, "expr.type.conv",
                                  "auto(...) with other than one expression");
    return decay_copy(context.location(at), values[0], braced);
}

Analysed<Expression> ExpressionRules::decay_copy(Location at, Expression value,
                                                 bool braced)
{
    ScratchFrame<Expression> values(context.scratch);
    values.append(value);
    if (value.is_type_dependent() || of_current_instantiation(value.type())) {
        auto form = DependentConstruct::DecayCopy;
        if (braced)
            form = DependentConstruct::BracedDecayCopy;
        return made_dependent(at, DependentForm::Construct,
                              static_cast<uint8_t>(form), values.span(),
                              context.dependent_type());
    }
    auto deduced = PlaceholderRules(context).deduced_type(
        at, none_value, Type::placeholder(), value);
    if (!deduced)
        return deduced.failure();
    Type to = deduced->completed;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary, .place = at});
    return initialization.of_type(
        initialization.direct_initialize(to, at, values), to);
}

Optional<Type> ExpressionRules::destination_of(SyntaxElement at) const
{
    if (at.is_token() || at.index() != initializes.node)
        return none_value;
    return initializes.destination;
}

/* [ext:gnu_compound_literals]: ( T ) { ... }: "In C++, a compound literal
   designates a temporary object that only lives until the end of its
   full-expression": a prvalue of T, list-initialized */
Analysed<Expression>
ExpressionRules::compound_literal(GnuCompoundLiteral written)
{
    auto parts = syntax::compound_literal(written);
    /* [ext:clang_vla]: the type-id's bounds are evaluated with it */
    BoundsCollector bounds(context);
    auto to = DeclarationRules(context).type_id(parts.type);
    if (!to)
        return also(to.failure(), parts.list);
    Optional<Expression> written_bounds =
        bounds.take(context.location(parts.type));
    if (Checked made = TemplateRules(context).complete(*to); !made)
        return made.failure();
    if (to->as_reference() || to->is_void() || to->as_function_type() ||
        (to->as_class() && !to->is_complete()))
        return context.not_yet(written, "ext:gnu_compound_literals",
                               "a compound literal of this type");
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Temporary, .written = written});
    auto made = initialization.of_type(
        initialization.list_initialize(*to, BracedInitList(parts.list), true),
        *to);
    if (made && to->as_array() && of_namespace_scope())
        return static_literal(*made);
    return with_bounds(written_bounds, made);
}

/* whether what is analysed now is in no function, class or template */
bool ExpressionRules::of_namespace_scope() const
{
    return !context.enclosing_function() && !context.within.unevaluated &&
           !context.within.in_default_argument &&
           context.scope().kind() == ScopeKind::Namespace;
}

/* ... "If the compound literal occurs outside the body of a function" ([impl.
   clang]: of an array, in C++): `made` initializes an object of static storage
   duration, the literal an lvalue */
Analysed<Expression> ExpressionRules::static_literal(Expression made)
{
    Evaluator evaluator(context, EvaluationPurpose::Language);
    EvaluationResult result = evaluator.static_object(made);
    if (result.status == EvaluationStatus::Unsupported)
        return context.not_yet(made.where(), "ext:gnu_compound_literals",
                               "a compound literal of this type");
    if (result.status != EvaluationStatus::Value) {
        Location at = made.where();
        if (result.at)
            at = result.at->where();
        return context.ill_formed(at, "ext:gnu_compound_literals",
                                  "initializer element is not a compile-time "
                                  "constant");
    }
    auto block = static_cast<uint32_t>(result.value.low);
    context.compound_literal_blocks.append(block);
    return Expression(new (context) ConstantResult(
        made, made.type(), ValueCategory::Lvalue,
        ConstantValue::of(ConstantAddress::of_temporary(block).value())));
}

/* [expr.type.conv]/2: "If the initializer is a parenthesized single
   expression, the type conversion expression is equivalent to the
   corresponding cast expression ([expr.cast])." (`T(e)` of a keyword's
   type parses as a call: either comes here) */
Analysed<Expression> ExpressionRules::type_conversion(SyntaxElement at,
                                                      SyntaxElement type,
                                                      SyntaxElement list)
{
    if (type.is(StandardKeyword::Auto))
        return decay_copy(at, list, false);
    auto to = DeclarationRules(context).converted_type(type);
    if (!to)
        return also_items(to.failure(), list);
    ScratchFrame<SyntaxElement> arguments(context.scratch);
    syntax::expression_list_items(list, &arguments);
    bool expands = false;
    for (SyntaxElement argument : arguments)
        expands = expands || argument.is(PreprocessingOpOrPunc::Ellipsis);
    /* [temp.dep.expr]/3: T(...) of a dependent T other than one
       expression's cast, made at instantiation */
    if (expands || (to->is_dependent() && !to->as_deduced_class() &&
                    arguments.size() != 1)) {
        ScratchFrame<Expression> values(context.scratch);
        if (Checked analysed = call_arguments(arguments, &values); !analysed)
            return analysed.failure();
        return made_dependent(context.location(at), DependentForm::Construct,
                              static_cast<uint8_t>(DependentConstruct::Cast),
                              values.span(), *to);
    }
    /* /2: "the expression is a prvalue of the specified type whose result
       object is direct-initialized ([dcl.init]) with the initializer": of
       a class, by its constructors ([dcl.init]/17.6.2; one expression's
       cast notation is the same, [expr.static.cast]/4) */
    if (Checked made =
            TemplateRules(context).complete(*to, context.location(at));
        !made)
        return made.failure();
    if (Checked complete = enumeration_complete(context.location(at), *to);
        !complete)
        return complete.failure();
    /* (a member class of a class template may be defined after it,
       [temp.mem.class]/1: each specialization's is asked) */
    if (auto c = to->as_class();
        c && !to->is_complete() && !Declaration(*c).is_pattern()) {
        /* ([temp.res]/8: of a type-dependent operand, the instantiation's to
           complete) */
        ScratchFrame<Expression> values(context.scratch);
        if (Checked analysed = call_arguments(arguments, &values); !analysed)
            return analysed.failure();
        bool dependent = false;
        for (Expression value : values)
            dependent = dependent || value.is_type_dependent() ||
                        of_current_instantiation(value.type());
        if (dependent)
            return made_dependent(
                context.location(at), DependentForm::Construct,
                static_cast<uint8_t>(DependentConstruct::Cast), values.span(),
                *to);
        Failed failed = context.ill_formed(at, "expr.type.conv",
                                           "'{}' is an incomplete type", *to);
        context.note(c->where(), "forward declaration of '{}'",
                     Declaration(*c));
        return failed;
    }
    /* [temp.dep.expr]/3: T() of the current instantiation whose default
       member initializers are still to be written, made at instantiation */
    if (auto c = to->as_class(); c && arguments.empty() &&
                                 Declaration(*c).is_pattern() &&
                                 InitializationRules::awaits_initializer(*c) &&
                                 c->default_constructor_is_implicit())
        return made_dependent(context.location(at), DependentForm::Construct,
                              static_cast<uint8_t>(DependentConstruct::Cast),
                              CheckedSpan<const Expression>(), *to);
    ScratchFrame<Expression> values(context.scratch);
    if (Checked analysed = call_arguments(arguments, &values); !analysed)
        return analysed.failure();
    /* /2: "Otherwise, the expression is a prvalue of the specified type
       whose result object is direct-initialized ([dcl.init]) with the
       initializer" */
    /* ([temp.deduct]/8: several values of a scalar type or void, valid with
       no template arguments, are each instantiation's error) */
    if (!to->as_class() && !to->as_deduced_class() && values.size() > 1)
        for (Expression value : values)
            if (value.is_type_dependent())
                return made_dependent(
                    context.location(at), DependentForm::Construct,
                    static_cast<uint8_t>(DependentConstruct::Cast),
                    values.span(), *to);
    if (to->as_class() || to->as_deduced_class() || values.size() != 1 ||
        values[0].kind() == ExpressionKind::BracedList) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Temporary,
                      .written = at,
                      .destination = destination_of(at),
                      .cast = cast_spelling(WrittenCast::Functional)});
        auto made = initialization.of_type(
            initialization.direct_initialize(*to, context.location(at), values),
            *to);
        if (made)
            context.constructed(*made, WrittenCast::Functional, values.span());
        if (made && values.size() == 1 &&
            values[0].kind() == ExpressionKind::BracedList)
            context.written_as_list(*made, values[0]);
        return made;
    }
    return explicit_conversion(at, *to, values[0], WrittenCast::Functional);
}

} // namespace cplusplus::sema

} // extern "C++"
