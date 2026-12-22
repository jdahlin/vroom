/*
 * placeholder-deduction.cpp: [dcl.type.auto.deduct] a variable's auto,
 * replaced by the type deduced from its initializer.
 *
 *     placeholder-type-specifier:
 *         type-constraint_opt auto
 *         type-constraint_opt decltype ( auto )
 *
 * Of the forms of T, the ones template argument deduction from a call
 * ([temp.deduct.call]) answers without a template: cv auto, cv auto *,
 * cv auto &, auto &&.  A braced initializer (std::initializer_list<U>
 * or one element) and a type-constraint are refused.
 */
#include "declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [dcl.type.auto.deduct]/2.2: E, the variable's initializer, analysed */
Analysed<Expression> DeclarationRules::placeholder_initializer(
    SyntaxElement id, SyntaxElement placeholder, SyntaxElement initializer)
{
    /* [dcl.spec.auto]/4: each declarator "shall be followed by a
       non-empty initializer" */
    if (!initializer)
        return context.ill_formed(id, "dcl.spec.auto",
                                  "declaration of variable '{}' with deduced "
                                  "type 'auto' requires an initializer",
                                  context.name(id));
    using Result = Analysed<SyntaxElement>;
    auto written =
        Initializer(initializer)
            .visit(Overloaded{
                [&](Initializer) -> Result {
                    return context.not_yet(initializer, "dcl.type.auto.deduct",
                                           "this initializer");
                },
                [&](EqualInitializer equal) -> Result {
                    SyntaxElement clause =
                        syntax::equal_initializer_clause(equal);
                    if (!clause.is_token() &&
                        BracedInitList::accepts(clause.kind()))
                        return context.not_yet(
                            placeholder, "dcl.type.auto.deduct",
                            "auto deduced from a braced-init-list");
                    return clause;
                },
                /* [dcl.spec.auto]/4: "the expression-list shall be a
           single assignment-expression" */
                [&](ParenthesizedInitializer list) -> Result {
                    ScratchFrame<SyntaxElement> items(context.scratch);
                    syntax::parenthesized_initializer_items(list, &items);
                    if (items.size() != 1)
                        return context.not_yet(
                            list, "dcl.spec.auto",
                            "auto with an initializer of other "
                            "than one expression");
                    return items[0];
                },
                [&](BracedInitList) -> Result {
                    return context.not_yet(
                        placeholder, "dcl.type.auto.deduct",
                        "auto deduced from a braced-init-list");
                },
            });
    if (!written)
        return written.failure();
    ExpressionRules expressions(context);
    return expressions.expression(*written);
}

/* [temp.deduct.call]/2: "If P is not a reference type: If A is an array
   type, the pointer type produced by the array-to-pointer standard
   conversion is used in place of A ...; If A is a function type, the
   pointer type produced by the function-to-pointer standard conversion
   ...; If A is a cv-qualified type, the top-level cv-qualifiers of A's
   type are ignored for type deduction" */
static Type decayed(Context &context, Type argument)
{
    if (auto array = argument.as_array())
        return context.pointer_to(array->element());
    if (argument.as_function_type())
        return context.pointer_to(argument);
    return argument.unqualified();
}

/* [temp.deduct.call]/4: U, of a deduced A that P's cv-qualifiers
   `of_p` qualify: A without them */
static Type without(Context &context, Type a, CvQualifiers of_p)
{
    CvQualifiers left = a.qualifiers();
    left.const_ = left.const_ && !of_p.const_;
    left.volatile_ = left.volatile_ && !of_p.volatile_;
    return context.qualified(a.unqualified(), left);
}

/* `declared` with `replacement` in the place of its placeholder (of a
   dependent one's, when `undeduced`) */
static Type with_placeholder(Context &context, Type declared, Type replacement)
{
    if (auto pointer = declared.as_pointer())
        return context.qualified(context.pointer_to(with_placeholder(
                                     context, pointer->pointee(), replacement)),
                                 declared.qualifiers());
    if (auto reference = declared.as_reference())
        return context.reference_to(
            with_placeholder(context, reference->referred(), replacement),
            reference->is_lvalue());
    return context.qualified(replacement, declared.qualifiers());
}

/* [temp.inst]/1: the pattern's variable's type, dependent() in the place of
   auto, deduced from the substituted initializer */
Analysed<Type> DeclarationRules::deduced_again(Location at, Name name,
                                               Type undeduced,
                                               Expression initial)
{
    Type declared = with_placeholder(context, undeduced, Type::placeholder());
    auto deduced = deduced_type(at, name, declared, initial);
    if (!deduced)
        return deduced.failure();
    return deduced->completed;
}

/* [dcl.type.auto.deduct]/4: T' from T and E, U deduced as from the call
   f(E) of `template <class U> void f(P)`, P being T with U for auto */
Analysed<DeclarationRules::Deduction>
DeclarationRules::deduced_type(Location id, Name name, Type declared,
                               Expression initial)
{
    /* [temp.dep.expr]/1: known in each specialization */
    if (initial.is_type_dependent())
        return Deduction{.replacement = context.dependent_type(),
                         .completed = with_placeholder(
                             context, declared, context.dependent_type())};
    Type argument = initial.type();
    /* [temp.deduct.call]/3: "If P is a cv-qualified type, the top-level
       cv-qualifiers of P's type are ignored for type deduction" (kept
       in T') */
    if (declared.is_placeholder()) {
        /* [dcl.type.auto.deduct]/2: "In the case of ... an operand of type
           void, T shall be either decltype(auto) or cv auto": of a
           variable, no deduced void is an object type ([basic.def]/5) */
        if (argument.is_void())
            return context.ill_formed(id, "basic.def",
                                      "variable has incomplete type 'void'");
        Type u = decayed(context, argument);
        return Deduction{.replacement = u,
                         .completed =
                             context.qualified(u, declared.qualifiers())};
    }
    /* [temp.deduct.call]/3: "If P is a reference type, the type referred
       to by P is used for type deduction" */
    if (auto reference = declared.as_reference()) {
        Type referred = reference->referred();
        if (!referred.is_placeholder())
            return context.not_yet(id, "dcl.type.auto.deduct",
                                   "this declared type with auto");
        /* [temp.deduct.call]/3: "If P is a forwarding reference and the
           argument is an lvalue, the type 'lvalue reference to A' is used
           in place of A" (auto&& is one: [temp.deduct.call]/3) */
        if (!reference->is_lvalue() && !referred.qualifiers().any()) {
            if (initial.is_lvalue()) {
                Type u = context.reference_to(argument, true);
                return Deduction{.replacement = u, .completed = u};
            }
            return Deduction{.replacement = argument,
                             .completed =
                                 context.reference_to(argument, false)};
        }
        /* (a void A deduces a reference to void: ill-formed as clang
           puts it) */
        if (argument.is_void())
            return context.ill_formed(initial.where(), "dcl.type.auto.deduct",
                                      "variable has incompatible initializer "
                                      "of type 'void'");
        /* [temp.deduct.call]/4: "the deduced A (i.e., the type referred
           to by the reference) can be more cv-qualified than the
           transformed A": U is A, P's own cv-qualifiers added */
        return Deduction{.replacement =
                             without(context, argument, referred.qualifiers()),
                         .completed = context.reference_to(
                             context.qualified(argument, referred.qualifiers()),
                             reference->is_lvalue())};
    }
    /* [temp.deduct.call]/4.2: "The transformed A can be another pointer
       ... type that can be converted to the deduced A via a function
       pointer conversion and/or qualification conversion": of cv auto *,
       U is the pointee of A with P's pointee qualifiers added */
    if (auto pointer = declared.as_pointer()) {
        Type pointee = pointer->pointee();
        if (!pointee.is_placeholder())
            return context.not_yet(id, "dcl.type.auto.deduct",
                                   "this declared type with auto");
        Type transformed = decayed(context, argument);
        auto from = transformed.as_pointer();
        /* [dcl.type.auto.deduct]/4: "If the deduction fails, the
           declaration is ill-formed" */
        if (!from)
            return context.ill_formed(
                id, "dcl.type.auto.deduct",
                "variable '{}' with type 'auto *' has incompatible "
                "initializer of type '{}'",
                name, argument);
        Type deduced = context.qualified(from->pointee(), pointee.qualifiers());
        return Deduction{
            .replacement =
                without(context, from->pointee(), pointee.qualifiers()),
            .completed = context.qualified(context.pointer_to(deduced),
                                           declared.qualifiers())};
    }
    return context.not_yet(id, "dcl.type.auto.deduct",
                           "this declared type with auto");
}

} // namespace cplusplus::sema2
