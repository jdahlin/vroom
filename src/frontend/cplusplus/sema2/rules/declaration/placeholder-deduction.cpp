/*
 * placeholder-deduction.cpp: [dcl.type.auto.deduct] a variable's auto,
 * replaced by the type deduced from its initializer.
 *
 *     placeholder-type-specifier:
 *         type-constraint_opt auto
 *         type-constraint_opt decltype ( auto )
 *
 * of a function, by the type deduced from its return statements, and of a
 * templated variable or function in each instantiation.  A type-constraint
 * that depends on a template parameter is checked by each instantiation.
 */
#include "declarations.h"
#include "../../context/specializations.h"
#include "../overload/overloaded-address.h"
#include "../expression/decltype-type.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../template/class-deduction.h"
#include "../template/constraint-expressions.h"
#include "../template/templates.h"
#include "placeholder-deduction.h"
#include "variables.h"

namespace cplusplus::sema2
{

/* [dcl.type.auto.deduct]/2.2: E, the variable's initializer, analysed */
Analysed<Expression> PlaceholderRules::placeholder_initializer(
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
    /* [temp.variadic]/5: of the one initializer-clause: each instantiation
       has to make one of it */
    SyntaxElement expansion;
    auto written =
        Initializer(initializer)
            .visit(Overloaded{
                [&](Initializer) -> Result {
                    return context.not_yet(initializer, "dcl.type.auto.deduct",
                                           "this initializer");
                },
                [&](EqualInitializer equal) -> Result {
                    return syntax::equal_initializer_clause(equal);
                },
                /* [dcl.spec.auto]/4: "the expression-list shall be a
                   single assignment-expression" */
                [&](ParenthesizedInitializer list) -> Result {
                    ScratchFrame<SyntaxElement> items(context.scratch);
                    syntax::parenthesized_initializer_items(list, &items);
                    if (items.size() == 1 && !items[0].is_token() &&
                        BracedInitList::accepts(items[0].kind()))
                        return context.ill_formed(
                            list, "dcl.type.auto.deduct",
                            "cannot deduce type for variable '{}' with type "
                            "'auto' from parenthesized initializer list",
                            context.name(id));
                    if (items.size() == 1)
                        return items[0];
                    if (items.size() == 2 &&
                        items[1].is(PreprocessingOpOrPunc::Ellipsis)) {
                        expansion = items[1];
                        return items[0];
                    }
                    if (items.empty())
                        return context.ill_formed(
                            list, "dcl.spec.auto",
                            "initializer for variable '{}' with type 'auto' "
                            "is empty",
                            context.name(id));
                    return context.ill_formed(
                        items[1], "dcl.spec.auto",
                        "initializer for variable '{}' with type 'auto' "
                        "contains multiple expressions",
                        context.name(id));
                },
                /* [dcl.type.auto.deduct]/2.2: "If the initialization is
                   direct-list-initialization then the braced-init-list
                   shall contain only a single assignment-expression" */
                [&](BracedInitList list) -> Result {
                    ScratchFrame<syntax::ListClause> items(context.scratch);
                    syntax::list_clauses(list, &items);
                    if (items.size() == 1)
                        expansion = items[0].expansion;
                    if (items.size() == 1 && !items[0].designation &&
                        (items[0].item.is_token() ||
                         !BracedInitList::accepts(items[0].item.kind())))
                        return items[0].item;
                    if (items.size() == 1 && !items[0].designation)
                        return context.ill_formed(
                            list, "dcl.type.auto.deduct",
                            "cannot deduce type for variable '{}' with type "
                            "'auto' from nested initializer list",
                            context.name(id));
                    if (items.size() == 1)
                        return context.not_yet(list, "dcl.type.auto.deduct",
                                               "auto deduced from this "
                                               "braced-init-list");
                    if (items.empty())
                        return context.ill_formed(
                            list, "dcl.type.auto.deduct",
                            "initializer for variable '{}' with type 'auto' "
                            "is empty",
                            context.name(id));
                    return context.ill_formed(
                        items[1].item, "dcl.type.auto.deduct",
                        "initializer for variable '{}' with type 'auto' "
                        "contains multiple expressions",
                        context.name(id));
                },
            });
    if (!written)
        return written.failure();
    auto analysed = InitializationRules(context).clause(*written);
    if (!analysed)
        return analysed;
    if (expansion)
        return ExpressionRules(context).pack_expansion(expansion, *analysed);
    return OverloadedAddress(context).settled(*analysed);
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
    return context.unqualified(argument);
}

/* [temp.deduct.call]/4: U, of a deduced A that P's cv-qualifiers
   `of_p` qualify: A without them */
static Type without(Context &context, Type a, CvQualifiers of_p)
{
    CvQualifiers left = a.qualifiers();
    left.const_ = left.const_ && !of_p.const_;
    left.volatile_ = left.volatile_ && !of_p.volatile_;
    left.space = left.left_space(of_p);
    return context.qualified(context.unqualified(a), left);
}

/* [temp.deduct.type]/8: the part of A that stands where P, a declared type,
   has its placeholder (P's cv-qualifiers there left out); none when the
   two are not of one form */
Optional<Type> placeholder_part(Context &context, Type p, Type a)
{
    if (p.is_placeholder())
        return without(context, a, p.qualifiers());
    if (auto pointer = p.as_pointer()) {
        auto from = a.as_pointer();
        if (!from)
            return none_value;
        return placeholder_part(context, pointer->pointee(), from->pointee());
    }
    if (auto reference = p.as_reference()) {
        auto from = a.as_reference();
        if (!from || from->is_lvalue() != reference->is_lvalue())
            return none_value;
        return placeholder_part(context, reference->referred(),
                                from->referred());
    }
    if (auto array = p.as_array()) {
        auto from = a.as_array();
        if (!from)
            return none_value;
        return placeholder_part(context, array->element(), from->element());
    }
    if (auto member = p.as_member_pointer()) {
        auto from = a.as_member_pointer();
        if (!from || (!member->class_type().is_dependent() &&
                      !(from->class_type() == member->class_type())))
            return none_value;
        return placeholder_part(context, member->member_type(),
                                from->member_type());
    }
    /* [impl.clang]: an atomic placeholder is deduced from a value alone */
    if (auto atomic = p.as_atomic()) {
        if (a.as_atomic())
            return none_value;
        return placeholder_part(context, atomic->value(), a.unqualified());
    }
    auto function = p.as_function_type();
    auto from = a.as_function_type();
    if (!function || !from)
        return none_value;
    return placeholder_part(context, function->return_type(),
                            from->return_type());
}

/* [dcl.type.auto.deduct]/4: "T' is obtained by substituting the deduced
   U into P" */
Type with_placeholder(Context &context, Location at, Type p, Type u)
{
    if (p.is_placeholder())
        return context.qualified(u, p.qualifiers());
    if (!p.has_placeholder())
        return p;
    if (auto pointer = p.as_pointer())
        return context.qualified(context.pointer_to(with_placeholder(
                                     context, at, pointer->pointee(), u)),
                                 p.qualifiers());
    if (auto reference = p.as_reference())
        return context.reference_to(
            with_placeholder(context, at, reference->referred(), u),
            reference->is_lvalue());
    if (auto array = p.as_array()) {
        Type element = with_placeholder(context, at, array->element(), u);
        if (array->has_bound())
            return context.array_of(element, array->bound());
        if (array->has_dependent_bound())
            return context.dependent_array_of(
                element, context.expression(array->dependent_bound()));
        return context.array_of(element, none_value);
    }
    if (auto member = p.as_member_pointer())
        return context.qualified(
            context.member_pointer_to(
                member->class_type(),
                with_placeholder(context, at, member->member_type(), u)),
            p.qualifiers());
    if (auto atomic = p.as_atomic())
        return context.qualified(context.atomic_of(with_placeholder(
                                     context, at, atomic->value(), u)),
                                 p.qualifiers());
    FunctionType function = *p.as_function_type();
    FunctionParameters list = context.parameters_start();
    list.object_cv = function.qualifiers().cv;
    list.object_ref = function.qualifiers().ref;
    list.variadic = function.is_variadic();
    list.non_throwing = function.is_noexcept();
    for (Type parameter : function.parameter_types())
        context.add_parameter(
            list, {.type = parameter, .where = at, .name = none_value});
    Type made = context.function_type(
        with_placeholder(context, at, function.return_type(), u), list);
    context.drop_parameters(list);
    return made;
}

/* [dcl.type.auto.deduct]/4: "if the initialization is
   copy-list-initialization, std::initializer_list<U>": U from each clause
   ([temp.deduct.call]/1), then the specialization; a dependent clause
   makes it dependent */
Analysed<Type> PlaceholderRules::deduced_list_type(Location at, Expression list)
{
    Optional<Type> element;
    bool braced = false;
    for (Expression clause : list.arguments()) {
        /* [temp.deduct.call]/1: an initializer list for a parameter U is a
           non-deduced context: another clause gives U */
        if (clause.kind() == ExpressionKind::BracedList) {
            braced = true;
            continue;
        }
        if (clause.kind() == ExpressionKind::Designated)
            return context.ill_formed(at, "temp.deduct.call",
                                      "cannot deduce type of an initializer "
                                      "list of initializer lists");
        if (clause.type().is_dependent())
            return context.dependent_type();
        Type u = decayed(context, clause.type());
        if (element && !(*element == u))
            return context.ill_formed(clause.where(), "temp.deduct.call",
                                      "deduced conflicting types ('{}' vs "
                                      "'{}') for initializer list element "
                                      "type",
                                      *element, u);
        element = u;
    }
    if (!element && braced)
        return context.ill_formed(at, "temp.deduct.call",
                                  "cannot deduce type of an initializer list "
                                  "of initializer lists");
    if (!element)
        return context.ill_formed(at, "temp.deduct.call",
                                  "cannot deduce type of an empty "
                                  "initializer list");
    /* [dcl.init.list]/2: "if the header <initializer_list> is not imported
       or included prior to a use of std::initializer_list ... the program is
       ill-formed" */
    Optional<Template> of = std_class_template(context, "initializer_list");
    if (!of)
        return context.ill_formed(at, "dcl.init.list",
                                  "cannot deduce type of initializer list "
                                  "because std::initializer_list was not "
                                  "found; include <initializer_list>");
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    arguments.append(TemplateArgument::of_type(*element));
    /* [temp.dep.type]/1: of objects of the current instantiation */
    if (context.is_dependent(arguments[0]))
        return context.dependent_type();
    TemplateRules templates(context);
    for (uint32_t rest = 1; rest < of->parameter_count(); rest++) {
        auto given = templates.default_argument(*of, rest, arguments.span());
        if (!given) {
            context.note(context.location(at),
                         "in instantiation of default argument for '{}' "
                         "required here",
                         of->name());
            return given.failure();
        }
        if (!*given)
            return context.not_yet(at, "dcl.init.list",
                                   "this std::initializer_list");
        arguments.append(**given);
    }
    auto made = templates.class_specialization(*of, arguments.span(), at);
    if (!made)
        return made.failure();
    return Type::of_class(*made);
}

/* [dcl.type.auto.deduct]/5: "If the placeholder is the
   decltype(auto) type-specifier, T shall be the placeholder alone.  The
   type deduced for T is determined as described in [dcl.type.simple], as
   though e had been the operand of the decltype" */
Type PlaceholderRules::decltype_of(Expression e)
{
    context.keeps_written_parameters(e.type());
    /* [dcl.type.decltype]/1.3: "if E is an unparenthesized id-expression or
       an unparenthesized class member access, decltype(E) is the type of the
       entity named by E" */
    if (e.parentheses() == 0) {
        switch (e.kind()) {
        case ExpressionKind::Name:
            if (auto variable = e.named().as_variable())
                return variable->type();
            return e.type();
        case ExpressionKind::Enumerator:
            return e.type();
        case ExpressionKind::Member:
            return e.accessed_member().type();
        default:
            break;
        }
    }
    return decltype_of_expression(context, e);
}

/* the type of the variable `id` declared with a class template's name, and
   its initialization when it is written */
Analysed<VariableRules::DeducedClass>
VariableRules::deduced_class_variable(SyntaxElement id, Type declared,
                                      const DeclSpecifiers &specifiers,
                                      SyntaxElement initializer)
{
    /* /2: "the initialization performed is that of the object declared", and
       these declare none */
    if (!initializer &&
        (specifiers.storage.kind == StorageClass::Extern || place.in_class))
        return context.ill_formed(
            id, "dcl.type.class.deduct",
            "declaration of variable '{}' with deduced type '{}' requires an "
            "initializer",
            context.name(id), declared);
    DeducedClass made{.replacement = declared, .initial = none_value};
    if (initializer) {
        EnteredScope in_head(context, place.head.value_or(context.scope()));
        InitializationRules initialization(
            context,
            {.kind = InitializedEntity::Kind::Variable, .written = id});
        auto initial = initialization.initialize(declared, initializer);
        if (!initial)
            return initial.failure();
        made.initial = *initial;
        if (initial->type().as_class())
            made.replacement = context.qualified(
                context.unqualified(initial->type()), declared.qualifiers());
    } else {
        ScratchFrame<Expression> none(context.scratch);
        auto deduced = ClassDeduction(context).deduced(
            declared, context.location(id), none, ClassDeduction::Form::Direct);
        if (!deduced)
            return deduced.failure();
        if (deduced->as_deduced_class())
            return context.not_yet(id, "over.match.class.deduct",
                                   "a dependent class template deduced from "
                                   "no initializer");
        made.replacement = *deduced;
    }
    /* [dcl.type.class.deduct]/2: "If a declaration contains more than one
       init-declarator, ... the type that replaces the placeholder ... shall
       be the same" */
    Type unqualified = context.unqualified(made.replacement);
    if (specifiers.first_deduced && !specifiers.first_deduced->is_dependent() &&
        !unqualified.is_dependent() &&
        !(*specifiers.first_deduced == unqualified))
        return context.ill_formed(
            specifiers.placeholder, "dcl.type.class.deduct",
            "template arguments deduced as '{}' in declaration of '{}' and "
            "deduced as '{}' in declaration of '{}'",
            *specifiers.first_deduced, context.name(specifiers.first_id),
            unqualified, context.name(id));
    specifiers.first_deduced = unqualified;
    specifiers.first_id = id;
    return made;
}

/* clang's error of a declaration no U fits */
Failed PlaceholderRules::not_deduced(Location at, Optional<Name> variable,
                                     Type declared, Expression initial)
{
    if (variable)
        return context.ill_formed(at, "dcl.type.auto.deduct",
                                  "variable '{}' with type '{}' has "
                                  "incompatible initializer of type '{}'",
                                  *variable, declared, initial.type());
    return context.ill_formed(initial.where(), "dcl.type.auto.deduct",
                              "cannot deduce return type '{}' from returned "
                              "value of type '{}'",
                              declared, initial.type());
}

/* [dcl.type.auto.deduct]/4: T' from T and E, U deduced as from the call
   f(E) of `template <class U> void f(P)`, P being T with U for auto; of
   the variable `variable`, or a function's return type */
Analysed<PlaceholderRules::Deduction>
PlaceholderRules::unconstrained_type(Location at, Optional<Name> variable,
                                     Type declared, Expression initial)
{
    Type argument = initial.type();
    bool list = initial.kind() == ExpressionKind::BracedList;
    if (auto of = declared.as_deduced_class()) {
        /* (initialized already: a prvalue of the class deduced) */
        auto c = argument.as_class();
        Optional<Specialization> specialization;
        if (c && initial.is_prvalue())
            specialization = c->specialization();
        Type completed = context.dependent_type();
        if (specialization && specialization->of() == *of) {
            completed = context.qualified(context.unqualified(argument),
                                          declared.qualifiers());
        } else {
            auto form = ClassDeduction::Form::Copy;
            if (list)
                form = ClassDeduction::Form::List;
            auto deduced =
                ClassDeduction(context).deduced(declared, at, initial, form);
            if (!deduced)
                return deduced.failure();
            if (!deduced->as_deduced_class())
                completed = *deduced;
        }
        return Deduction{.replacement = completed, .completed = completed};
    }
    /* /2: "If E is a braced-init-list, ..., T shall be cv auto": a
       function's return type is never deduced from one */
    if (list && !variable)
        return context.ill_formed(initial.where(), "dcl.type.auto.deduct",
                                  "cannot deduce return type from "
                                  "initializer list");
    /* (a type-dependent initializer: deduced by each instantiation) */
    Deduction later{.replacement = context.dependent_type(),
                    .completed = context.dependent_type()};
    if (list) {
        if (declared.is_decltype_auto())
            return context.ill_formed(at, "dcl.type.auto.deduct",
                                      "cannot deduce 'decltype(auto)' from "
                                      "initializer list");
        auto made = deduced_list_type(at, initial);
        if (!made)
            return made.failure();
        argument = *made;
    }
    if (argument.is_dependent())
        return later;
    context.keeps_written_parameters(argument);
    if (declared.is_decltype_auto()) {
        if (declared.qualifiers().any())
            return context.ill_formed(at, "dcl.type.auto.deduct",
                                      "'decltype(auto)' cannot be combined "
                                      "with other type specifiers");
        Type u = decltype_of(initial);
        if (u.is_dependent())
            return later;
        if (u.is_void() && variable)
            return context.ill_formed(at, "basic.def",
                                      "variable has incomplete type 'void'");
        return Deduction{.replacement = u, .completed = u};
    }
    /* [temp.deduct.call]/3: "If P is a cv-qualified type, the top-level
       cv-qualifiers of P's type are ignored for type deduction" (kept
       in T') */
    if (declared.is_placeholder()) {
        /* [dcl.type.auto.deduct]/2: "In the case of ... an operand of type
           void, T shall be either decltype(auto) or cv auto": of a
           variable, no deduced void is an object type ([basic.def]/5) */
        if (argument.is_void() && variable)
            return context.ill_formed(at, "basic.def",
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
        if (referred.is_decltype_auto())
            return context.ill_formed(at, "dcl.type.auto.deduct",
                                      "'decltype(auto)' cannot be combined "
                                      "with other type specifiers");
        /* [temp.deduct.call]/3: "If P is a forwarding reference and the
           argument is an lvalue, the type 'lvalue reference to A' is used
           in place of A" (auto&& is one: [temp.deduct.call]/3) */
        if (referred.is_placeholder() && !reference->is_lvalue() &&
            !referred.qualifiers().any()) {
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
        if (referred.is_placeholder())
            return Deduction{
                .replacement =
                    without(context, argument, referred.qualifiers()),
                .completed = context.reference_to(
                    context.qualified(argument, referred.qualifiers()),
                    reference->is_lvalue())};
        auto u = placeholder_part(context, referred, argument);
        if (!u)
            return not_deduced(at, variable, declared, initial);
        return Deduction{.replacement = *u,
                         .completed =
                             with_placeholder(context, at, declared, *u)};
    }
    /* [temp.deduct.call]/4.2: "The transformed A can be another pointer
       ... type that can be converted to the deduced A via a function
       pointer conversion and/or qualification conversion": of cv auto *,
       U is the pointee of A with P's pointee qualifiers added */
    auto u = placeholder_part(context, declared, decayed(context, argument));
    /* [dcl.type.auto.deduct]/4: "If the deduction fails, the
       declaration is ill-formed" */
    if (!u)
        return not_deduced(at, variable, declared, initial);
    return Deduction{.replacement = *u,
                     .completed = with_placeholder(context, at, declared, *u)};
}

/* the placeholder in P, a declared type, that has a type-constraint */
static Optional<Type> constrained_part(Type p)
{
    if (p.placeholder_constraint())
        return p;
    if (auto pointer = p.as_pointer())
        return constrained_part(pointer->pointee());
    if (auto reference = p.as_reference())
        return constrained_part(reference->referred());
    if (auto array = p.as_array())
        return constrained_part(array->element());
    if (auto member = p.as_member_pointer())
        return constrained_part(member->member_type());
    if (auto atomic = p.as_atomic())
        return constrained_part(atomic->value());
    if (auto function = p.as_function_type())
        return constrained_part(function->return_type());
    return none_value;
}

Analysed<Type> DeclarationRules::constrained_auto(SyntaxElement written,
                                                  Type base)
{
    auto constraint = ConstraintRules(*this).type_constraint(
        TypeConstraint(written), Type::placeholder());
    if (!constraint)
        return constraint.failure();
    return context.constrained_placeholder(base,
                                           constraint->written_variable());
}

/* [dcl.type.auto.deduct]/6: "For a placeholder-type-specifier with a
   type-constraint, the immediately-declared constraint ([temp.param]) of
   the type-constraint for the type deduced for the placeholder shall be
   satisfied" */
Checked PlaceholderRules::placeholder_constraint_holds(Location at,
                                                       Type declared,
                                                       Type deduced)
{
    Optional<Type> part = constrained_part(declared);
    if (!part)
        return done;
    Specialization written =
        context.specialization(*part->placeholder_constraint());
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    for (TemplateArgument argument : written.arguments())
        arguments.append(argument);
    /* (the placeholder's place: the first argument, or the first element
       of the pack it opens) */
    if (arguments[0].kind == TemplateArgumentKind::Pack) {
        Specialization elements = context.elements(arguments[0]);
        ScratchFrame<TemplateArgument> rest(context.scratch);
        rest.append(TemplateArgument::of_type(deduced));
        for (uint32_t i = 1; i < elements.argument_count(); i++)
            rest.append(elements.argument(i));
        TemplateArgument packed = Specializations(context).pack(rest.span());
        arguments.set(0, packed);
    } else {
        arguments.set(0, TemplateArgument::of_type(deduced));
    }
    auto held = TemplateRules(context).concept_satisfied(written.of(),
                                                         arguments.span(), at);
    if (!held)
        return held.failure();
    if (holds(*held))
        return done;
    Failed failed = context.ill_formed(
        at, "dcl.type.auto.deduct", "deduced type '{}' does not satisfy '{}'",
        deduced, written.of().name());
    if (!context.is_trapping()) {
        TemplateRules templates(context);
        templates.explain_concept(
            templates.concept_id(written.of(), arguments.span()), at,
            "because");
    }
    return failed;
}

/* [dcl.type.auto.deduct]/4, /6 */
Analysed<PlaceholderRules::Deduction>
PlaceholderRules::deduced_type(Location at, Optional<Name> variable,
                               Type declared, Expression initial)
{
    auto made = unconstrained_type(at, variable, declared, initial);
    if (!made || made->replacement.is_dependent())
        return made;
    Optional<Type> part = constrained_part(declared);
    if (!part)
        return made;
    /* (arguments of the type-constraint that are not yet known: each
       instantiation deduces anew) */
    if (part->is_dependent())
        return Deduction{.replacement = context.dependent_type(),
                         .completed = context.dependent_type()};
    if (Checked held =
            placeholder_constraint_holds(at, declared, made->replacement);
        !held)
        return held.failure();
    return made;
}

/* [dcl.type.auto.deduct]/2.1: "for a non-discarded return statement that
   occurs in a function declared with a return type that contains a
   placeholder type, T is the declared return type and E is the operand of
   the return statement.  If the return statement has no operand, then E is
   void()".  The return type from here on ([dcl.spec.auto]/10), or the same
   as an earlier return's (/8) */
Analysed<Type> PlaceholderRules::deduce_return(Function f, Location at,
                                               Optional<Expression> operand)
{
    Type declared = f.declared_return_type();
    Type completed = Type::fundamental(FundamentalType::Void);
    if (operand && !operand->type().is_void()) {
        /* [class.copy.elision]/3 (C++23, P2266R3): an implicitly movable
           operand is an xvalue, also for the deduction (decltype(auto) of an
           unparenthesized name is the type of the variable) */
        Expression asked = *operand;
        bool names = declared.is_decltype_auto() && asked.parentheses() == 0;
        if (context.has(LanguageFeature::SimplerImplicitMove) && !names &&
            !asked.is_type_dependent() &&
            InitializationRules::is_implicitly_movable(asked))
            asked = InitializationRules::moved(context, asked);
        auto deduced = deduced_type(f.where(), none_value, declared, asked);
        if (!deduced)
            return deduced.failure();
        completed = deduced->completed;
    } else if (declared.is_placeholder() || declared.is_decltype_auto()) {
        if (!declared.is_dependent())
            if (Checked held = placeholder_constraint_holds(f.where(), declared,
                                                            completed);
                !held)
                return held.failure();
        completed = completed.qualified(declared.qualifiers());
    } else if (operand && declared.as_reference() && f.has_undeduced_return()) {
        return context.ill_formed(f.where(), "dcl.ref",
                                  "cannot form a reference to 'void'");
    } else {
        /* /2: "If E is ... or an operand of type void, T shall be either
           decltype(auto) or cv auto" */
        return context.ill_formed(at, "dcl.type.auto.deduct",
                                  "cannot deduce return type '{}' from "
                                  "returned value of type 'void'",
                                  declared);
    }
    /* [ext:gnu_attributes]: what calls it may then be of the returned
       expression's typedef-name */
    if (operand) {
        Type returned = completed.without_reference();
        if (auto pointer = returned.as_pointer()) {
            if (context.has_realigned(pointer->pointee()))
                context.carry_alignment(pointer->pointee(),
                                        Context::Carried::Pointee);
        } else if (context.has_realigned(returned)) {
            auto alias = expression_alias(context, *operand);
            if (!alias || *alias)
                context.carry_alignment(returned, Context::Carried::Result);
        }
    }
    if (f.has_undeduced_return()) {
        if (completed.as_function_type() || completed.as_array())
            return context.ill_formed(
                at, "dcl.fct", "function cannot return type '{}'", completed);
        context.deduce_return_type(f, completed);
        return completed;
    }
    if (!(f.return_type() == completed))
        return context.ill_formed(at, "dcl.spec.auto",
                                  "'auto' in return type deduced as '{}' here "
                                  "but deduced as '{}' in earlier return "
                                  "statement",
                                  completed, f.return_type());
    return completed;
}

/* [dcl.spec.auto]/3: "If the declared return type of the function contains
   a placeholder type, the return type of the function is deduced from
   non-discarded return statements, if any, in the body": without any, from
   a return without an operand ([stmt.return]/2) */
Checked PlaceholderRules::finish_return_deduction(Function f)
{
    if (!f.has_undeduced_return() || f.is_templated() ||
        context.scope().is_templated())
        return done;
    Type declared = f.return_type();
    if (!declared.is_placeholder() && !declared.is_decltype_auto())
        return context.ill_formed(f.where(), "dcl.spec.auto",
                                  "cannot deduce return type '{}' for function "
                                  "with no return statements",
                                  declared);
    auto made = deduce_return(f, f.where(), none_value);
    if (!made)
        return made.failure();
    return done;
}

/* [dcl.spec.auto]/11: "If the name of an entity with an undeduced
   placeholder type appears in an expression, the program is ill-formed" */
Checked PlaceholderRules::return_deduced(Location at, Function f)
{
    if (!f.has_undeduced_return())
        return done;
    /* /12: "Return type deduction for a templated entity that is a function
       or function template with a placeholder in its declared type occurs
       when the definition is instantiated even if the function body
       contains a return statement with a non-type-dependent operand." */
    if (Checked defined = TemplateRules(context).define(f); !defined)
        return defined;
    if (!f.has_undeduced_return())
        return done;
    if (f.is_templated())
        return context.not_yet(at, "dcl.spec.auto",
                               "a templated function of deduced return type "
                               "used in its template");
    /* (or its template's: the error is in the body) */
    bool refused =
        f.is_refused() || (context.after_syntax_errors && f.has_failed_body());
    if (auto made_from = f.specialization())
        if (auto pattern = made_from->of().pattern())
            refused = refused || pattern->as_function()->is_refused() ||
                      (context.after_syntax_errors &&
                       pattern->as_function()->has_failed_body());
    if (refused)
        return context.refused_quietly();
    Failed failed = context.ill_formed(
        at, "dcl.spec.auto",
        "function '{}' with deduced return type cannot be used before it is "
        "defined",
        Declaration(f));
    context.note(f.where(), "'{}' declared here", Declaration(f));
    return failed;
}

} // namespace cplusplus::sema2
