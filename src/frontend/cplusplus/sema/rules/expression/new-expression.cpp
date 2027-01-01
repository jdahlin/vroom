/*
 * new-expression.cpp: [expr.new]: the type and the
 * bound, the allocation function ([expr.new]/12-/21) and the deallocation
 * function that takes the storage back when the initialization throws
 * (/24-/28).  In a template the parts of a new-expression that depends on
 * its parameters are kept, and analysed by new_values at instantiation.
 */
module;

#include <ranges>
#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :syntax;
import :rules_basic;
import :rules_class;
import :rules_conversion;
import :rules_declaration;
import :rules_initialization;
import :rules_overload;
import :rules_template;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

/* /1: the type of a new-type-id, or of its elements when `bound` is the first
   `[ ]` of its noptr-new-declarator */
struct NewType {
    Type type;
    /* [dcl.spec.auto]/2: a placeholder in it, as written */
    SyntaxElement placeholder;
    bool array = false;
    SyntaxElement bracket, bound;
};

/* [ext:gnu_attributes] what a new-expression allocates of a typedef-name's
   alignment: beyond the plain operator new's, a delete-expression would have
   to know it from the pointer's type, which drops it */
static Checked new_alignment(DeclarationRules &declarations, SyntaxElement at,
                             Type specified, Type built, AliasAlignment alias,
                             bool array)
{
    Context &context = declarations.context;
    if (!alias)
        return done;
    AliasAlignment kept = kept_alias(specified, built, alias);
    if (kept.dependent || kept.bytes > 16)
        return context.not_yet(at, "expr.new",
                               "aligned allocation of a typedef-name's "
                               "alignment");
    if (!array || !kept.bytes || built.is_dependent() || specified.as_array())
        return done;
    return declarations.aligned_element(at, built, kept.bytes);
}

static Analysed<NewType> new_type_id(DeclarationRules &declarations,
                                     NewTypeId written)
{
    Context &context = declarations.context;
    DeclSpecifiers specifiers{.placeholder_allowed = true,
                              .class_template_allowed = true};
    auto type = declarations.decl_specifier_seq(written.type_specifier_seq(),
                                                true, specifiers);
    using Part = syntax::NewDeclaratorPart;
    ScratchFrame<Part> parts(context.scratch);
    syntax::new_declarator_parts(written, &parts);
    Failures failures;
    failures.add(type);
    /* the type as far as it is built; absent after a failed specifier */
    Optional<Type> built;
    if (type)
        built = *type;
    bool array = false;
    SyntaxElement bracket, bound;
    uint32_t first_bracket = 0;
    for (uint32_t i = 0; i < parts.size(); i++) {
        Part part = parts[i];
        if (part.kind == Part::Kind::Operator && !failures) {
            auto pointer = declarations.ptr_operator(PtrOperator(part.written),
                                                     *built, false);
            if (!pointer)
                failures.add(pointer.failure());
            else
                built = *pointer;
        }
        /* [expr.new]/7: "The attribute-specifier-seq in a
           noptr-new-declarator appertains to the associated array type." */
        if (part.kind == Part::Kind::Attributes)
            failures.add(
                attributes(context, part.written, AttributeSubject::Type));
        if (part.kind == Part::Kind::Bracket && !array) {
            array = true;
            first_bracket = i;
            bracket = part.written;
            bound = part.bound;
        }
    }
    /* /8: "Every constant-expression in a noptr-new-declarator shall be a
       converted constant expression ... of type std::size_t"; the first
       `[ ]` alone holds an expression.  After a failure there is no array
       to make, but each bound is still analysed */
    ExpressionRules expressions(context);
    for (uint32_t i = parts.size(); i-- > 0;) {
        Part part = parts[i];
        if (part.kind != Part::Kind::Bracket || i == first_bracket)
            continue;
        if (failures) {
            if (part.bound)
                failures.add(expressions.expression(part.bound));
            continue;
        }
        auto made = declarations.array_suffix(part.written, part.bound, *built,
                                              SyntaxElement());
        if (!made)
            failures.add(made.failure());
        else
            built = *made;
    }
    if (!failures)
        failures.add(new_alignment(declarations, written, *type, *built,
                                   specifiers.alias, array));
    if (failures) {
        /* the first bound, which new_expression analyses otherwise */
        if (bound)
            failures.add(expressions.expression(bound));
        return failures.failed();
    }
    return NewType{.type = *built,
                   .placeholder = specifiers.placeholder,
                   .array = array,
                   .bracket = bracket,
                   .bound = bound};
}

/* ... or of the type-id in its parentheses */
static Analysed<NewType> new_parenthesized_type(DeclarationRules &declarations,
                                                SyntaxElement type_id)
{
    Context &context = declarations.context;
    cplusplus::TypeId view(type_id);
    DeclSpecifiers specifiers{.placeholder_allowed = true,
                              .class_template_allowed = true};
    auto type = declarations.decl_specifier_seq(view.type_specifier_seq(), true,
                                                specifiers);
    if (!type)
        return type.failure();
    Type specified = *type;
    if (SyntaxElement abstract = view.abstract_declarator()) {
        if (!syntax::PtrAbstractDeclarator::accepts(abstract.kind()))
            return context.not_yet(abstract,
                                   syntax_kind_subclause(abstract.kind()),
                                   syntax_kind_name(abstract.kind()));
        type = declarations.abstract_declarator(abstract, *type);
        if (!type)
            return type.failure();
    }
    if (Checked checked = new_alignment(declarations, type_id, specified, *type,
                                        specifiers.alias, false);
        !checked)
        return checked.failure();
    return NewType{.type = *type,
                   .placeholder = specifiers.placeholder,
                   .array = false,
                   .bracket = {},
                   .bound = {}};
}

Analysed<Expression> ExpressionRules::new_expression(NewExpression written)
{
    syntax::NewExpressionParts syntax_parts =
        syntax::new_expression_parts(written);
    DeclarationRules declarations(context);
    Analysed<NewType> named = Failed{Failure::Diagnosed};
    {
        /* [temp.res]/5: the type-id alone, not the initializer */
        Restore<bool> implied(context.typename_implied, true);
        /* [ext:clang_vla]: the outer bound written is the count below */
        BoundsCollector bounds(context);
        if (syntax_parts.new_type_id)
            named = new_type_id(declarations, syntax_parts.new_type_id);
        else
            named = new_parenthesized_type(declarations, syntax_parts.type_id);
    }
    if (!named) {
        ScratchFrame<SyntaxElement> rest(context.scratch);
        if (syntax_parts.placement)
            syntax::parenthesized_items(syntax_parts.placement, &rest);
        if (syntax_parts.parenthesized)
            syntax::parenthesized_items(syntax_parts.parenthesized, &rest);
        Failed failed = also_each(named.failure(), rest);
        if (syntax_parts.braced)
            return also(failed, syntax_parts.braced);
        return failed;
    }
    SyntaxElement type_written = syntax_parts.type_id;
    if (syntax_parts.new_type_id)
        type_written = syntax_parts.new_type_id;
    NewParts parts{.written = written,
                   .at = context.location(SyntaxElement(written)),
                   .type_at = context.location(type_written),
                   .global = syntax_parts.global,
                   .allocated = named->type,
                   .count = none_value,
                   .braced = syntax_parts.braced};
    /* [expr.new]/6: "If the expression in a noptr-new-declarator is
       present, it is implicitly converted to std::size_t."; "If the
       allocated type is an array ... the expression ... may be omitted"
       with a new-initializer that gives the bound */
    if (named->array) {
        if (named->type.as_reference() || named->type.is_void() ||
            named->type.as_function_type())
            return context.ill_formed(named->bracket, "dcl.array",
                                      "a new-expression of an array of this "
                                      "type");
        if (named->bound) {
            auto bound = expression(named->bound);
            if (!bound)
                return bound.failure();
            parts.count = *bound;
        } else {
            parts.allocated = context.array_of(named->type, none_value);
        }
    } else if (auto array = named->type.as_array();
               array &&
               (array->is_variable() || array->has_dependent_bound())) {
        /* [expr.new]/5: an array type in parentheses allocates as the
           array new does */
        if (array->is_variable())
            parts.count = context.expression(array->variable_bound());
        else
            parts.count = context.expression(array->dependent_bound());
        parts.allocated = array->element();
    }
    if (parts.allocated.is_variably_modified()) {
        if (parts.allocated.as_array())
            return context.ill_formed(parts.at, "expr.new",
                                      "array size is not a constant "
                                      "expression");
        return context.ill_formed(parts.at, "ext:clang_vla",
                                  "'new' cannot allocate object of variably "
                                  "modified type '{}'",
                                  parts.allocated);
    }
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (syntax_parts.placement)
        syntax::parenthesized_items(syntax_parts.placement, &items);
    ScratchFrame<Expression> placement(context.scratch);
    if (Checked analysed = call_arguments(items, &placement); !analysed) {
        ScratchFrame<SyntaxElement> rest(context.scratch);
        if (syntax_parts.parenthesized)
            syntax::parenthesized_items(syntax_parts.parenthesized, &rest);
        return also_each(analysed.failure(), rest);
    }
    if (placement.size() > UINT8_MAX)
        return context.not_yet(written, "expr.new",
                               "a new-placement of so many arguments");
    /* (of the current instantiation too: which constructor and allocation
       function it calls are the specialization's) */
    bool dependent = parts.allocated.is_dependent() ||
                     of_current_instantiation(parts.allocated.element_type()) ||
                     (parts.count && parts.count->is_type_dependent());
    for (Expression argument : placement)
        dependent = dependent || argument.is_type_dependent();
    /* (a braced-init-list is read by its rule as it is written; its
       clauses alone are kept for an instantiation) */
    ScratchFrame<SyntaxElement> clause_items(context.scratch);
    if (syntax_parts.parenthesized) {
        parts.form = NewInitializerForm::Parenthesized;
        syntax::parenthesized_items(syntax_parts.parenthesized, &clause_items);
    } else if (syntax_parts.braced) {
        parts.form = NewInitializerForm::Braced;
        /* (an array's elements are initialized clause by clause) */
        if (dependent || named->placeholder || parts.count || named->array) {
            if (!syntax::braced_init_list_items(
                    BracedInitList(syntax_parts.braced), &clause_items))
                return context.not_yet(syntax_parts.braced, "dcl.init.list",
                                       "a designated-initializer-list");
        }
    }
    ScratchFrame<Expression> clauses(context.scratch);
    if (Checked analysed = call_arguments(clause_items, &clauses); !analysed)
        return analysed.failure();
    /* [dcl.spec.auto]/4: "In a new-expression, ... the new-initializer
       shall be ... a single parenthesized expression" (or braced one) */
    if (named->placeholder && !parts.allocated.as_deduced_class()) {
        if (named->array)
            return context.ill_formed(named->placeholder, "expr.new",
                                      "cannot allocate array of 'auto'");
        if (clauses.size() > 1)
            return context.ill_formed(clause_items[1], "dcl.type.auto.deduct",
                                      "new expression for type '{}' contains "
                                      "multiple constructor arguments",
                                      parts.allocated);
        if (clauses.empty())
            return context.ill_formed(
                named->placeholder, "dcl.type.auto.deduct",
                "new expression for type '{}' requires a constructor "
                "argument",
                parts.allocated);
        /* [dcl.type.auto.deduct]/2.2: E is no braced-init-list here */
        if (clauses[0].kind() == ExpressionKind::BracedList) {
            const char *around = "parenthesized";
            if (parts.form == NewInitializerForm::Braced)
                around = "nested";
            return context.ill_formed(clause_items[0], "dcl.type.auto.deduct",
                                      "cannot deduce actual type for '{}' "
                                      "from {} initializer list",
                                      parts.allocated, around);
        }
    }
    return new_values(parts, placement, clauses);
}

/* [dcl.type.class.deduct]/2: "The placeholder is ... deduced ... from the
   new-initializer" */
Checked
ExpressionRules::deduce_allocated(NewParts &parts,
                                  const ScratchFrame<Expression> &clauses)
{
    Location at = parts.at;
    if (parts.count)
        return context.ill_formed(at, "dcl.type.class.deduct",
                                  "cannot form array of deduced class "
                                  "template specialization type");
    Analysed<Type> deduced = parts.allocated;
    if (parts.form == NewInitializerForm::Braced)
        deduced = ClassDeduction(context).deduced(
            parts.allocated, at,
            Expression(new (context) BracedListNode(at, clauses)),
            ClassDeduction::Form::List);
    else
        deduced = ClassDeduction(context).deduced(parts.allocated, at, clauses,
                                                  ClassDeduction::Form::Direct);
    if (!deduced)
        return deduced.failure();
    parts.allocated = *deduced;
    return done;
}

/* [dcl.type.auto.deduct]/2.2: a placeholder, from the one expression
   `clauses` are (a pack expanded may be another number of them) */
Checked
ExpressionRules::deduce_placeholder(NewParts &parts,
                                    const ScratchFrame<Expression> &clauses)
{
    if (clauses.empty())
        return context.ill_formed(
            parts.at, "dcl.type.auto.deduct",
            "new expression for type '{}' requires a constructor argument",
            parts.allocated);
    if (clauses.size() > 1)
        return context.ill_formed(clauses[1].where(), "dcl.type.auto.deduct",
                                  "new expression for type '{}' contains "
                                  "multiple constructor arguments",
                                  parts.allocated);
    auto deduced = PlaceholderRules(context).deduced_type(
        parts.at, none_value, parts.allocated, clauses[0]);
    if (!deduced)
        return deduced.failure();
    parts.allocated = deduced->completed;
    return done;
}

/* a new-expression of a template, its operands kept for the instantiations */
Expression
ExpressionRules::new_in_template(const NewParts &parts, NewForm form,
                                 const ScratchFrame<Expression> &placement,
                                 const ScratchFrame<Expression> &clauses)
{
    Type allocated = parts.allocated;
    ScratchFrame<Expression> kept(context.scratch);
    if (parts.count)
        kept.append(*parts.count);
    for (Expression argument : placement)
        kept.append(argument);
    for (Expression clause : clauses)
        kept.append(clause);
    /* /5: (T[] yields a pointer to T too) */
    if (auto array = allocated.as_array();
        array && !array->has_bound() && !parts.count) {
        form.unbounded = true;
        allocated = array->element();
    }
    /* [temp.dep.expr]/3: type-dependent when its type is */
    Expression made =
        new (context) NewNode(parts.at, context.pointer_to(allocated), form,
                              kept.span(), none_value, none_value);
    if (!allocated.has_placeholder() || allocated.as_deduced_class())
        return made;
    /* (/2: ... or the new-initializer that its placeholder is deduced from) */
    return made_dependent(parts.at, DependentForm::DeducedNew, 0,
                          CheckedSpan<const Expression>(&made, 1), none_value);
}

/* [expr.new]/1: an object of type `allocated`, or an array of them, may be
   made */
Checked ExpressionRules::may_be_allocated(Location at, Type allocated)
{
    if (Checked made = TemplateRules(context).complete(allocated); !made)
        return made;
    /* /1: "This type shall be a complete object type, but not an abstract
       class type or array thereof" */
    if (allocated.as_reference())
        return context.ill_formed(at, "expr.new",
                                  "cannot allocate reference type '{}' with "
                                  "new",
                                  allocated);
    if (allocated.as_function_type())
        return context.ill_formed(at, "expr.new",
                                  "cannot allocate function type '{}' with new",
                                  allocated);
    if (allocated.element_type().is_sizeless())
        return context.ill_formed(
            at, "expr.new", "allocation of sizeless type '{}'", allocated);
    if (!allocated.is_complete() && allocated.is_instantiation_dependent())
        return context.not_yet(at, "temp.dep.type",
                               "new of a member class defined later");
    if (!allocated.is_complete() || allocated.is_void())
        return context.ill_formed(
            at, "expr.new", "allocation of incomplete type '{}'", allocated);
    Type object = allocated.element_type();
    auto c = object.as_class();
    if (!c)
        return done;
    const std::array asked = {Type::of_class(*c)};
    auto abstract =
        trait_value(at, TypeTraitKind::IsAbstract, {asked.data(), 1});
    if (!abstract)
        return abstract.failure();
    if (abstract->value() != ConstantValue{})
        return context.ill_formed(at, "expr.new",
                                  "allocating an object of abstract class "
                                  "type '{}'",
                                  object.unqualified());
    return done;
}

/* what `function`, the allocation function, tells of the call in `form` */
Checked ExpressionRules::describe_allocation(Location at, Function function,
                                             NewForm &form)
{
    ParameterList parameters = function.parameters();
    /* [new.delete.placement]: the global functions that return their
       argument */
    bool global = function.scope().is_global();
    if (global && parameters.size() == 2 && !parameters.variadic()) {
        auto second = (*++parameters.begin()).type.as_pointer();
        form.reserved = second && second->pointee() ==
                                      Type::fundamental(FundamentalType::Void);
    }
    /* /23: "If the allocation function is a non-allocating form ..., the
       behavior is undefined if the allocation function returns null.
       Otherwise, if the allocation function has a non-throwing exception
       specification, ... the value of the new-expression is the null
       pointer" */
    if (Checked known = TemplateRules(context).exception_needed(function);
        !known)
        return known;
    if (parameters.exception_state() != ExceptionState::Known)
        return exception_unknown(at, function);
    /* [ext:gnu_check_new] */
    form.may_be_null =
        !form.reserved && (parameters.non_throwing() || context.checks_new());
    return done;
}

/* [expr.new]/24: "If any part of the object initialization described above
   terminates by throwing an exception and a suitable deallocation
   function can be found, the deallocation function is called" */
Analysed<Optional<Function>>
ExpressionRules::new_deallocation(const NewParts &parts, Function allocation,
                                  Optional<Expression> initializer,
                                  NewForm form)
{
    auto c = parts.allocated.element_type().as_class();
    Optional<Function> deallocation;
    bool throws = false;
    if (initializer) {
        auto throwing = initialization_throws(*initializer);
        if (!throwing)
            return throwing.failure();
        throws = *throwing;
    } else if (c) {
        throws = default_construction_throws(*c);
    }
    /* ([class.access]: a class's own is checked, called or not) */
    bool declared = c && !parts.global &&
                    !class_deallocation_functions(
                         context, *c,
                         Name::allocation(true, static_cast<bool>(parts.count)))
                         .empty();
    if (!form.reserved && (throws || declared)) {
        auto matching = placement_deallocation(parts, allocation);
        if (!matching)
            return matching.failure();
        if (throws)
            deallocation = *matching;
    }
    return deallocation;
}

/* [expr.new]/1, /6-/28, of the analysed parts */
Analysed<Expression>
ExpressionRules::new_values(NewParts parts,
                            const ScratchFrame<Expression> &placement,
                            const ScratchFrame<Expression> &clauses)
{
    Location at = parts.at;
    if (parts.allocated.as_deduced_class())
        if (Checked deduced = deduce_allocated(parts, clauses); !deduced)
            return deduced.failure();
    if (parts.allocated.has_placeholder() &&
        !parts.allocated.as_deduced_class()) {
        bool known = true;
        for (Expression clause : clauses)
            known = known && !clause.is_type_dependent();
        if (known)
            if (Checked deduced = deduce_placeholder(parts, clauses); !deduced)
                return deduced.failure();
    }
    bool dependent = parts.allocated.is_dependent() ||
                     of_current_instantiation(parts.allocated.element_type()) ||
                     (parts.count && parts.count->is_type_dependent());
    for (Expression argument : placement)
        dependent = dependent || argument.is_type_dependent();
    for (Expression clause : clauses)
        dependent = dependent || clause.is_type_dependent() ||
                    converts_at_instantiation(clause.type(),
                                              parts.allocated.element_type());
    NewForm form{.placement = static_cast<uint8_t>(placement.size()),
                 .written = parts.form,
                 .counted = static_cast<bool>(parts.count),
                 .dependent = dependent,
                 .global = parts.global};
    if (dependent)
        return new_in_template(parts, form, placement, clauses);
    /* /5: "When the allocated type is an array type, ... the new-expression
       yields a pointer to the initial element (if any) of the array": a
       typedef's array too */
    if (!parts.count)
        if (auto array = parts.allocated.as_array()) {
            auto elements = new_array_bound(parts, *array, clauses);
            if (!elements)
                return elements.failure();
            Expression bound = new (context)
                LiteralExpression(at, Type::fundamental(context.size_type()),
                                  *elements, LiteralCategory::Integer);
            parts.count = bound;
            parts.allocated = array->element();
            form.counted = true;
        }
    Type allocated = parts.allocated;
    LambdaEscapes(context).allocated(at, allocated);
    if (Checked checked = may_be_allocated(at, allocated); !checked)
        return checked.failure();
    Type object = allocated.element_type();
    auto c = object.as_class();
    if (parts.count) {
        auto bound = array_bound(at, *parts.count, allocated);
        if (!bound)
            return bound.failure();
        parts.count = *bound;
        /* /21: an array's elements are destroyed when one throws */
        if (c)
            if (Checked checked = AccessRules(context).destructor_accessible(
                    at, *c, AccessRules::Destroyed::Variable);
                !checked)
                return checked.failure();
    }
    auto initializer = new_initializer(parts, clauses);
    if (!initializer)
        return initializer.failure();
    AllocationRules rules(context);
    bool aligned = rules.new_extended(object);
    /* /18: "the alignment ... is passed ... If no matching function is
       found and the allocated object type has new-extended alignment, the
       alignment argument is removed" */
    ScratchFrame<Expression> converted(context.scratch);
    auto allocation = allocation_for(parts, aligned, placement, &converted);
    if (!allocation)
        return allocation.failure();
    Function function = **allocation;
    form.initialized = static_cast<bool>(*initializer);
    form.replaceable = function.is_replaceable_allocation();
    if (Checked known = describe_allocation(at, function, form); !known)
        return known.failure();
    if (parts.count && !form.reserved)
        form.cookie = rules.array_cookie(allocated);
    auto deallocation = new_deallocation(parts, function, *initializer, form);
    if (!deallocation)
        return deallocation.failure();
    form.deallocated = static_cast<bool>(*deallocation);
    form.placement = static_cast<uint8_t>(converted.size());
    /* /28: a usual one frees what a new-expression without a new-placement
       allocated */
    if (*deallocation) {
        auto usual =
            usual_parameters(**deallocation, allocation_types(context));
        form.placement_deallocation = !usual || form.placement != 0;
        if (!form.placement_deallocation) {
            form.deallocation_sized = usual->sized;
            form.deallocation_aligned = usual->aligned;
        }
    }
    ScratchFrame<Expression> operands(context.scratch);
    if (parts.count)
        operands.append(*parts.count);
    if (*initializer)
        operands.append(**initializer);
    for (Expression argument : converted)
        operands.append(argument);
    return new (context) NewNode(at, context.pointer_to(allocated), form,
                                 operands.span(), function, *deallocation);
}

/* /8: an array's own bound, or "If the expression in the
   noptr-new-declarator is omitted" the number of elements its initializer
   gives ([dcl.init.aggr]/9, [dcl.init]/17.5) */
Analysed<uint64_t>
ExpressionRules::new_array_bound(const NewParts &parts, ArrayType array,
                                 const ScratchFrame<Expression> &clauses)
{
    if (array.has_bound())
        return array.bound();
    if (parts.form == NewInitializerForm::None)
        return context.ill_formed(parts.at, "expr.new",
                                  "array size must be specified in new "
                                  "expression with no initializer");
    if (clauses.empty() && parts.form == NewInitializerForm::Parenthesized)
        return context.ill_formed(parts.at, "expr.new",
                                  "cannot determine allocated array size from "
                                  "initializer");
    if (clauses.empty())
        return 0;
    bool text = clauses.size() == 1 &&
                clauses[0].kind() == ExpressionKind::StringLiteral;
    if (parts.form == NewInitializerForm::Parenthesized && !text)
        return clauses.size();
    auto made =
        InitializationRules(context,
                            {.kind = InitializedEntity::Kind::Allocated,
                             .written = parts.written,
                             .place = parts.at})
            .list_initialize(
                parts.allocated,
                Expression(new (context) BracedListNode(parts.at, clauses)),
                false);
    if (!made)
        return made.failure();
    return made->type().as_array()->bound();
}

/* /7-/9: the bound as a value of type std::size_t */
Analysed<Expression> ExpressionRules::array_bound(Location at, Expression bound,
                                                  Type element)
{
    Type type = bound.type().loaded_type();
    /* /6: "it is implicitly converted to std::size_t" */
    if (type.as_class() || type.is_floating_point()) {
        auto converted =
            InitializationRules(context,
                                {.kind = InitializedEntity::Kind::Temporary,
                                 .written = {},
                                 .place = at})
                .copy_initialize(Type::fundamental(context.size_type()), bound);
        if (!converted)
            return converted.failure();
        bound = *converted;
        type = bound.type();
    }
    auto enumeration = type.as_enumeration();
    bool unscoped = enumeration && !enumeration->is_scoped();
    if (!unscoped && !type.is_integral())
        return context.ill_formed(at, "expr.new",
                                  "array size expression must have integral or "
                                  "unscoped enumeration type, not '{}'",
                                  type);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = {},
                  .place = at});
    auto prvalue = initialization.pointer_value(bound);
    if (!prvalue)
        return prvalue.failure();
    if (!prvalue->is_value_dependent()) {
        auto constant = ConstantExpressionRules(context).evaluate_operand(
            *prvalue, ConstantExpressionRules::Report::Refusals);
        if (!constant)
            return constant.failure();
        /* /8: "If the expression is a core constant expression that is
           erroneous, the program is ill-formed" (/9: negative, or a size
           past the implementation's limit) */
        if (*constant) {
            bool signed_ = context.is_signed(prvalue->type().representation());
            FundamentalType given = prvalue->type().representation();
            common::Int128 asked = context.integer_of(**constant, given);
            if (signed_ && asked < 0)
                return context.ill_formed(at, "expr.new",
                                          "array size is negative");
            auto layout = context.layout(element);
            constexpr uint64_t most = (uint64_t{1} << 61) - 1;
            if (layout && layout->size &&
                static_cast<common::UInt128>(asked) > most / layout->size)
                return context.ill_formed(at, "expr.new",
                                          "array is too large ({} elements)",
                                          GroupedInteger{asked});
        }
    }
    return ConversionRules(context).integral(*prvalue, context.size_type());
}

/* the elements `count` asks for, when it is a constant (of 16 bits) */
Analysed<Optional<uint64_t>> ExpressionRules::constant_count(Expression count)
{
    Optional<uint64_t> bound;
    if (count.is_value_dependent())
        return bound;
    auto constant = ConstantExpressionRules(context).evaluate_operand(
        count, ConstantExpressionRules::Report::Refusals);
    if (!constant)
        return constant.failure();
    if (*constant) {
        common::Int128 elements =
            context.integer_of(**constant, context.size_type());
        if (elements >= 0 && elements <= UINT16_MAX)
            bound = static_cast<uint64_t>(elements);
    }
    return bound;
}

/* /22: "If the new-initializer is omitted, the object is
   default-initialized ... Otherwise, the new-initializer is interpreted
   according to the initialization rules of [dcl.init] for
   direct-initialization": the initializer of the object, or of each of an
   array's elements (none: nothing to run) */
Analysed<Optional<Expression>>
ExpressionRules::new_initializer(const NewParts &parts,
                                 const ScratchFrame<Expression> &clauses)
{
    Location at = parts.at;
    Type object = parts.allocated.element_type();
    auto c = object.as_class();
    bool array = parts.count || parts.allocated.as_array();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Allocated,
                  .written = parts.written,
                  .place = at});
    /* /24: "If the new-expression creates an array of objects of class
       type, the destructor is potentially invoked" */
    if (c && array)
        if (Checked checked = AccessRules(context).destructor_accessible(
                at, *c, AccessRules::Destroyed::Temporary);
            !checked)
            return checked.failure();
    if (parts.form == NewInitializerForm::None) {
        /* [dcl.init]/7 */
        Analysed<Optional<Expression>> made = Optional<Expression>();
        if (c) {
            Restore<Optional<Location>> constructed(
                context.within.constructed_at, parts.type_at);
            made = initialization.default_initialize(parts.written, at, *c);
            if (!made)
                return made;
        }
        if (!object.is_const())
            return made;
        /* ([impl.clang]: said at the type) */
        Location place = at;
        if (parts.type_at)
            place = *parts.type_at;
        Type whole = parts.allocated;
        if (parts.count) {
            auto bound = constant_count(*parts.count);
            if (!bound)
                return bound.failure();
            whole = context.array_of(whole, *bound);
        }
        if (Checked checked = VariableRules::const_initialized(
                context, place, whole, ConstexprKind::None);
            !checked)
            return checked.failure();
        return made;
    }
    Analysed<Expression> made = Failed{Failure::Diagnosed};
    if (array) {
        /* [dcl.init]/17.5, [dcl.init.list]/3.3: ( ) and { } value-initialize
           every element */
        bool empty = clauses.empty();
        if (parts.braced) {
            ScratchFrame<SyntaxElement> items(context.scratch);
            empty = syntax::braced_init_list_items(BracedInitList(parts.braced),
                                                   &items) &&
                    items.empty();
        }
        Optional<uint64_t> bound;
        const bool braced = parts.form == NewInitializerForm::Braced;
        if (parts.count && (!empty || (c && braced))) {
            auto constant = constant_count(*parts.count);
            if (!constant)
                return constant.failure();
            bound = *constant;
        }
        /* (an array of no elements constructs none) */
        if (empty && bound.value_or(1) != 0) {
            if (c) {
                ScratchFrame<Expression> none(context.scratch);
                Restore<Optional<Location>> constructed(
                    context.within.constructed_at, parts.type_at);
                /* [dcl.init.aggr]/5: of { }, "copy-initialized from an empty
                   initializer list" */
                if (braced)
                    made = initialization.empty_list_initialize(object, at);
                else
                    made =
                        initialization.construct(parts.written, at, *c, none);
            } else {
                made = initialization.value_initialize(object, at);
            }
        } else {
            made = initialization.new_array_list(parts.allocated, bound,
                                                 clauses, braced, at);
        }
    } else if (parts.form == NewInitializerForm::Braced) {
        /* (an instantiation's, whose braces are its clauses) */
        if (parts.braced) {
            auto list =
                initialization.braced_list(BracedInitList(parts.braced));
            if (!list)
                return list.failure();
            made =
                initialization.list_initialize(parts.allocated, *list, false);
            if (made)
                context.written_as_list(*made, *list);
        } else
            made = initialization.list_initialize(
                parts.allocated,
                Expression(new (context) BracedListNode(at, clauses)), false);
    } else if (c) {
        Restore<Optional<Location>> constructed(context.within.constructed_at,
                                                parts.type_at);
        /* /22: "the new-initializer is interpreted according to the
           initialization rules of [dcl.init] for direct-initialization" */
        initialization.direct = true;
        made = initialization.construct(parts.written, at, *c, clauses);
    } else if (clauses.empty()) {
        made = initialization.value_initialize(parts.allocated, at);
    } else if (clauses.size() != 1) {
        return context.ill_formed(at, "dcl.init",
                                  "excess elements in scalar initializer");
    } else {
        made = initialization.direct_initialize(parts.allocated, at, clauses);
    }
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* /19: "Overload resolution is performed on a function call created by
   assembling an argument list.  The first argument is the amount of space
   requested, and has type std::size_t.  If the type of the allocated
   object has new-extended alignment, the next argument is the type's
   alignment, and has type std::align_val_t.  If the new-placement syntax
   is used, the initializer-clauses in its expression-list are the
   succeeding arguments" */
Analysed<Optional<Function>>
ExpressionRules::allocation_for(const NewParts &parts, bool aligned,
                                const ScratchFrame<Expression> &placement,
                                ScratchFrame<Expression> *converted)
{
    Location at = parts.at;
    Type object = parts.allocated.element_type();
    Optional<Class> c = object.as_class();
    if (parts.global)
        c = none_value;
    AllocationRules rules(context);
    Name name = Name::allocation(false, static_cast<bool>(parts.count));
    if (aligned)
        rules.declare_alignment(at);
    auto found = rules.lookup(name, c, at);
    if (!found)
        return found.failure();
    AllocationTypes types = allocation_types(context);
    OwnedArray<Expression> passed;
    Optional<Function> chosen;
    uint32_t implied = 1;
    for (bool with_alignment : {true, false}) {
        if (with_alignment && !aligned)
            continue;
        ScratchFrame<Expression> arguments(context.scratch);
        arguments.append(new (context) DeclaredValue(at, types.size,
                                                     ValueCategory::Prvalue));
        if (with_alignment)
            arguments.append(new (context) DeclaredValue(
                at, *types.align, ValueCategory::Prvalue));
        implied = arguments.size();
        for (Expression argument : placement)
            arguments.append(argument);
        OverloadResolution resolution(context, at, name, arguments);
        if (Checked considered =
                consider_found(resolution, found->functions, arguments,
                               none_value, none_value);
            !considered)
            return considered.failure();
        OverloadResolution::Attempt attempt(resolution);
        /* (none viable with the alignment is no error: a lone candidate of
           that many parameters is otherwise chosen, to say why) */
        if (with_alignment) {
            auto viable = resolution.any_viable(attempt);
            if (!viable)
                return viable.failure();
            if (!*viable)
                continue;
        }
        auto best = resolution.best_viable_function(attempt);
        if (!best)
            return best.failure();
        chosen = *best;
        ScratchFrame<Type> parameters(context.scratch);
        for (Parameter parameter : chosen->parameters())
            parameters.append(parameter.type);
        ScratchFrame<SyntaxElement> written(context.scratch);
        ScratchFrame<Expression> values(context.scratch);
        auto given =
            pass_arguments(parts.written, at, parameters, arguments, written,
                           attempt.sequences, 0, &values, *chosen);
        if (!given)
            return given.failure();
        for (Expression value : values)
            passed.append(value);
        break;
    }
    if (found->in_class)
        if (Checked checked = AccessRules(context).accessible(
                at, *chosen, *object.as_class());
            !checked)
            return checked.failure();
    /* (the size and the alignment are lowering's) */
    for (uint32_t i = implied; i < passed.size(); i++)
        converted->append(passed[i]);
    return chosen;
}

/* /27: the type of the deallocation function a placement allocation
   function matches: void, its first parameter void * */
FunctionType ExpressionRules::deallocation_type(Function allocation)
{
    FunctionParameters list = context.parameters_start();
    bool first = true;
    for (Parameter parameter : allocation.parameters()) {
        if (first)
            parameter.type =
                context.pointer_to(Type::fundamental(FundamentalType::Void));
        first = false;
        context.add_parameter(list, parameter);
    }
    return *context
                .function_type(Type::fundamental(FundamentalType::Void), list)
                .as_function_type();
}

/* /27: "A declaration of a placement deallocation function matches the
   declaration of a placement allocation function if it has the same number
   of parameters and, after parameter transformations ([dcl.fct]), all
   parameter types except the first are identical.  If the lookup finds a
   single matching deallocation function, that function will be called;
   otherwise, no deallocation function will be called."; /26: a
   non-placement allocation function's, a usual one */
Analysed<Optional<Function>>
ExpressionRules::placement_deallocation(const NewParts &parts,
                                        Function allocation)
{
    Location at = parts.at;
    Type object = parts.allocated.element_type();
    Optional<Class> c = object.as_class();
    if (parts.global)
        c = none_value;
    AllocationRules rules(context);
    AllocationTypes types = allocation_types(context);
    ParameterList parameters = allocation.parameters();
    uint32_t plain = 1;
    uint32_t i = 0;
    for (Parameter parameter : parameters)
        if (i++ == 1 && types.align &&
            parameter.type.unqualified() == *types.align)
            plain = 2;
    bool array = static_cast<bool>(parts.count);
    if (parameters.size() == plain && !parameters.variadic()) {
        /* (a class's placement ones alone: none is called) */
        if (c) {
            LookupResult own = class_deallocation_functions(
                context, *c, Name::allocation(true, array));
            if (!own.empty() &&
                !usual_deallocation(own, types,
                                    {.sized = false,
                                     .aligned = rules.new_extended(object),
                                     .destroying = false}))
                return Optional<Function>();
        }
        auto usual = rules.usual({.of = c,
                                  .aligned = rules.new_extended(object),
                                  .array = array,
                                  .sized = true,
                                  .destroying = false},
                                 at);
        if (!usual)
            return usual.failure();
        return Optional<Function>(*usual);
    }
    auto found = rules.lookup(Name::allocation(true, array), c, at);
    if (!found)
        return found.failure();
    Optional<Function> matching;
    uint32_t matches = 0;
    /* (a template's specialization is deduced from the function type the
       declaration would match: void (void *, the allocation's others)) */
    Optional<FunctionType> wanted;
    for (Declaration d : found->functions) {
        auto f = d.as_function();
        if (auto t = d.as_template()) {
            if (parameters.variadic())
                return context.not_yet(at, "expr.new",
                                       "a placement deallocation function "
                                       "template of a variadic allocation");
            if (!wanted)
                wanted = deallocation_type(allocation);
            auto made = TemplateRules(context).addressed_specialization(
                *t, *wanted, {}, at);
            if (!made)
                return made.failure();
            f = *made;
        }
        if (!f)
            continue;
        ParameterList given = f->parameters();
        if (given.size() != parameters.size() ||
            given.variadic() != parameters.variadic())
            continue;
        bool same = true;
        uint32_t position = 0;
        for (auto [a, b] : std::views::zip(parameters, given))
            same = same && (position++ == 0 ||
                            a.type.unqualified() == b.type.unqualified());
        if (same) {
            matching = f;
            matches++;
        }
    }
    if (matches != 1)
        return Optional<Function>();
    /* /28: "If the lookup finds a usual deallocation function and that
       function, considered as a placement deallocation function, would have
       been selected as a match for the allocation function, the program is
       ill-formed." (clang's words, of a class's) */
    bool plain_one = false;
    for (Declaration d : found->functions)
        if (auto f = d.as_function())
            plain_one = plain_one || f->parameters().size() == 1;
    if (found->in_class && !matching->specialization() && !plain_one &&
        usual_parameters(*matching, types)) {
        Failed failed = context.ill_formed(
            at, "expr.new",
            "'new' expression with placement arguments refers to "
            "non-placement 'operator delete'");
        context.note(matching->where(), "'{}' declared here", matching->name());
        return failed;
    }
    /* [dcl.fct.def.delete]/2 */
    if (matching->is_deleted())
        return context.ill_formed(at, "dcl.fct.def.delete",
                                  "attempt to use a deleted function");
    if (found->in_class)
        if (Checked checked =
                AccessRules(context).accessible(at, *matching, *c);
            !checked)
            return checked.failure();
    if (Checked defined = TemplateRules(context).define(*matching); !defined)
        return defined.failure();
    return matching;
}

} // namespace cplusplus::sema

} // extern "C++"
