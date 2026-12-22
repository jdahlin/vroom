/*
 * cast-expression.cpp: [expr.cast] Explicit type conversion (cast
 * notation), [expr.type.conv] (functional notation) and the named casts
 * of [expr.static.cast], [expr.reinterpret.cast], [expr.const.cast] and
 * [expr.dynamic.cast]: the old analysis's explicit_conversion
 * (sema/expression/cast-expression.cpp), its branches in its order; one
 * whose types sema2 has no model of yet is refused where it stands.
 *
 *     cast-expression:
 *         unary-expression
 *         ( type-id ) cast-expression
 */
#include "expressions.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../conversion/standard-conversions.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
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
    return context.ill_formed(at, "expr.cast",
                              "cannot cast from type '{}' to '{}'",
                              operand.type(), to);
}

/* the conversion a static_cast of a value of enumeration type, or to one,
   performs (none: it has none) */
Analysed<Optional<ConversionKind>>
ExpressionRules::enumeration_cast(Expression value, Type result)
{
    Type from = value.type().unqualified();
    if (from == result)
        return Optional<ConversionKind>(ConversionKind::Identity);
    /* (a long double's, a _Float16's and a __bf16's values are not in
       the model yet) */
    auto unmodelled = unmodelled_floating(from.fundamental_type());
    if (!unmodelled)
        unmodelled = unmodelled_floating(result.fundamental_type());
    if (unmodelled && (from.is_floating_point() || result.is_floating_point()))
        return context.not_yet(value.where(), "conv.double",
                               unmodelled->conversion);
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
    if (to.is_dependent() || operand.is_type_dependent()) {
        return made_dependent(at, DependentForm::Cast,
                              static_cast<uint8_t>(kinds),
                              CheckedSpan<const Expression>(&operand, 1), to);
    }
    bool by_static = kinds != WrittenCast::Reinterpret;
    /* (the cast notation and the functional one may perform either) */
    if (to.as_reference())
        return context.not_yet(at, "expr.static.cast",
                               "a cast to a reference type");
    /* [expr.static.cast]/6: "Any expression can be explicitly converted
       to type cv void, in which case it becomes a discarded-value
       expression." */
    if (to.is_void()) {
        if (!by_static)
            return no_cast(at, kinds, operand, to);
        return new (context) ConversionExpression(
            at, operand, to.unqualified(), ConversionKind::ToVoid, kinds);
    }
    /* [expr.static.cast]/4 Note 2: an array is direct-initialized from
       the operand ([dcl.init.aggr]) */
    if (to.as_array() || to.as_function_type())
        return context.not_yet(at, "expr.static.cast",
                               "a cast to an array or function type");
    if (to.as_class() || operand.type().as_class())
        return context.not_yet(at, "expr.static.cast",
                               "a cast to or from a class type");
    InitializationRules initialization(context);
    auto value = initialization.pointer_value(operand);
    if (!value)
        return value.failure();
    Type from = value->type().unqualified();
    Type result = to.unqualified();
    /* [expr.reinterpret.cast]/2: "An expression of integral,
       enumeration, pointer, or pointer-to-member type can be explicitly
       converted to its own type; such a cast yields the value of its
       operand." */
    if (kinds == WrittenCast::Reinterpret && from == result &&
        (from.is_integral() || from.is_enumeration() || from.as_pointer()))
        return new (context) ConversionExpression(
            at, *value, result, ConversionKind::Identity, kinds);
    if (result.is_enumeration() || from.is_enumeration()) {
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
         (from.as_pointer() &&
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
    /* [expr.static.cast]/4: a null pointer constant converts implicitly
       to a pointer ([conv.ptr]/1) */
    if (result.as_pointer() && by_static && value->is_null_pointer_constant())
        return initialization.copy_initialize(result, *value);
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
    if ((result.as_pointer() && from.is_integral()) ||
        (from.as_pointer() && result.is_integral())) {
        if (kinds == WrittenCast::Static)
            return no_cast(at, kinds, *value, to);
        return context.not_yet(at, "expr.reinterpret.cast",
                               "a cast between a pointer and an integer");
    }
    if (result.as_pointer() || from.as_pointer())
        return context.not_yet(at, "expr.static.cast",
                               "a cast to or from a pointer type");
    return context.not_yet(at, "expr.cast",
                           "a cast to a type that has no rules");
}

/* [expr.cast]/1: "The result of the expression (T) cast-expression is of
   type T" */
Analysed<Expression> ExpressionRules::cast_notation(CastNotation written)
{
    auto cast = written.cast();
    auto to = DeclarationRules(context).type_id(cast.type());
    if (!to)
        return to.failure();
    auto operand = expression(cast.operand());
    if (!operand)
        return operand.failure();
    return explicit_conversion(written, *to, *operand, WrittenCast::Notation);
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
        return context.not_yet(keyword, "expr.const.cast", "const_cast");
    else if (keyword.is(StandardKeyword::DynamicCast))
        return context.not_yet(keyword, "expr.dynamic.cast", "dynamic_cast");
    auto to = DeclarationRules(context).type_id(written.type_id());
    if (!to)
        return to.failure();
    auto operand = expression(written.operand());
    if (!operand)
        return operand.failure();
    return explicit_conversion(at, *to, *operand, kinds);
}

/* whether `here` is within a template-declaration ([temp.res]) */
static bool in_template(Scope here)
{
    for (Optional<Scope> s = here; s; s = s->enclosing())
        if (s->is_template_parameters())
            return true;
    return false;
}

/* [expr.type.conv]/2: "Otherwise, the expression is a prvalue of the
   specified type whose result object is direct-initialized ([dcl.init])
   with the initializer.": T{...}, list-initialization ([dcl.init.list]) */
Analysed<Expression> ExpressionRules::braced_type_conversion(SyntaxElement at,
                                                             SyntaxElement type,
                                                             SyntaxElement list)
{
    auto to = DeclarationRules(context).simple_type_specifier(type);
    if (!to)
        return to.failure();
    if (to->is_void())
        return context.not_yet(at, "expr.type.conv", "void{}");
    /* [temp.dep.expr]/3: T{...} of a dependent T, or of a type-dependent
       element, made at instantiation */
    {
        ScratchFrame<SyntaxElement> items(context.scratch);
        bool designated =
            !syntax::braced_init_list_items(BracedInitList(list), &items);
        bool nested = designated;
        bool dependent = to->is_dependent();
        ScratchFrame<Expression> values(context.scratch);
        for (SyntaxElement item : items)
            nested = nested ||
                     (!item.is_token() && BracedInitList::accepts(item.kind()));
        if (dependent && nested)
            return context.not_yet(list, "dcl.init.list",
                                   "a nested or designated initializer list "
                                   "of a dependent type");
        /* (of a list that depends on nothing the errors are
           list_initialize's) */
        if (dependent || (!nested && in_template(context.scope()))) {
            Diagnostics::Trap trap(context);
            Checked analysed = call_arguments(items, &values);
            if (!analysed && !trap.sprung())
                return analysed.failure();
            for (Expression value : values)
                dependent = dependent || value.is_type_dependent();
            if (dependent)
                return made_dependent(context.location(at),
                                      DependentForm::Construct, 1,
                                      values.span(), *to);
        }
    }
    if (Checked made =
            TemplateRules(context).complete(*to, context.location(at));
        !made)
        return made.failure();
    if (auto c = to->as_class(); c && !to->is_complete()) {
        Failed failed = context.ill_formed(at, "expr.type.conv",
                                           "'{}' is an incomplete type", *to);
        context.note(c->where(), "forward declaration of '{}'",
                     Declaration(*c));
        return failed;
    }
    return InitializationRules(
               context,
               {.kind = InitializedEntity::Kind::Temporary, .written = at})
        .list_initialize(*to, BracedInitList(list));
}

/* [expr.type.conv]/2: "If the initializer is a parenthesized single
   expression, the type conversion expression is equivalent to the
   corresponding cast expression ([expr.cast])." (`T(e)` of a keyword's
   type parses as a call: either comes here) */
Analysed<Expression> ExpressionRules::type_conversion(SyntaxElement at,
                                                      SyntaxElement type,
                                                      SyntaxElement list)
{
    auto to = DeclarationRules(context).simple_type_specifier(type);
    if (!to)
        return to.failure();
    ScratchFrame<SyntaxElement> arguments(context.scratch);
    syntax::expression_list_items(list, &arguments);
    bool expands = false;
    for (SyntaxElement argument : arguments)
        expands = expands || argument.is(PreprocessingOpOrPunc::Ellipsis);
    /* [temp.dep.expr]/3: T(...) of a dependent T other than one
       expression's cast, made at instantiation */
    if (expands || (to->is_dependent() && arguments.size() != 1)) {
        ScratchFrame<Expression> values(context.scratch);
        if (Checked analysed = call_arguments(arguments, &values); !analysed)
            return analysed.failure();
        return made_dependent(context.location(at), DependentForm::Construct, 0,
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
    if (auto c = to->as_class()) {
        if (!to->is_complete()) {
            Failed failed = context.ill_formed(
                at, "expr.type.conv", "'{}' is an incomplete type", *to);
            context.note(c->where(), "forward declaration of '{}'",
                         Declaration(*c));
            return failed;
        }
        ScratchFrame<Expression> values(context.scratch);
        if (Checked analysed = call_arguments(arguments, &values); !analysed)
            return analysed.failure();
        return InitializationRules(
                   context,
                   {.kind = InitializedEntity::Kind::Temporary, .written = at})
            .construct(at, *c, values);
    }
    /* /2: "Otherwise, the expression is a prvalue of the specified type
       whose result object is direct-initialized ([dcl.init]) with the
       initializer": a scalar of more than one expression, in clang's
       words */
    if (arguments.size() > 1 && to->is_scalar())
        return context.ill_formed(at, "dcl.init",
                                  "excess elements in scalar initializer");
    if (arguments.size() != 1)
        return context.not_yet(at, "expr.type.conv",
                               "a type conversion of other than one "
                               "expression");
    auto operand = expression(arguments[0]);
    if (!operand)
        return operand.failure();
    return explicit_conversion(at, *to, *operand, WrittenCast::Functional);
}

} // namespace cplusplus::sema2
