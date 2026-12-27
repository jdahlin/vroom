/*
 * range-for.cpp: [stmt.ranged] The range-based for statement.
 *
 * [stmt.ranged]/1: "The range-based for statement
 *
 *     for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 *
 * is equivalent to
 *
 *     {
 *         init-statement_opt
 *         auto &&range = for-range-initializer ;
 *         auto begin = begin-expr ;
 *         auto end = end-expr ;
 *         for ( ; begin != end; ++begin ) {
 *             for-range-declaration = * begin ;
 *             statement
 *         }
 *     }"
 *
 * and is made as that, its three variables "defined for exposition only"
 * without a name.
 */
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "range-for.h"
#include "../basic/argument-dependent-lookup.h"
#include "../class/member-lookup.h"
#include "../declaration/coroutine-definition.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "../declaration/structured-binding.h"
#include "../declaration/variables.h"

namespace cplusplus::sema2
{

Expression RangeForRules::named(Variable variable)
{
    return new (context) VariableName(where, variable);
}

/* a variable without a name, `auto` (or auto &&) as `type` says */
Analysed<Variable> RangeForRules::exposition(Expression initializer, Type type)
{
    DeclarationRules declarations(context);
    return VariableRules(declarations)
        .initialized_variable({.at = where,
                               .id = {},
                               .name = Name(0),
                               .type = type,
                               .placeholder = true},
                              initializer);
}

Checked RangeForRules::begin(Expression initializer)
{
    if (initializer.kind() != ExpressionKind::BracedList &&
        initializer.type().is_void())
        return context.ill_formed(where, "stmt.ranged",
                                  "cannot use type 'void' as a range");
    auto held = exposition(initializer,
                           context.reference_to(Type::placeholder(), false));
    if (!held)
        return held.failure();
    range = *held;
    if (context.has(LanguageFeature::RangeForTemporaries))
        context.keep_temporaries(*held);
    Expression object = named(*held);
    Type type = object.type();
    if (auto array = type.as_array())
        return array_ends(object, *array);
    if (auto c = type.as_class()) {
        if (Checked complete = TemplateRules(context).complete(*c); !complete)
            return complete.failure();
        if (!type.is_complete())
            return context.ill_formed(where, "stmt.ranged",
                                      "cannot use incomplete type '{}' as a "
                                      "range",
                                      type);
        return class_ends(object, *c);
    }
    return associated_ends(object);
}

/* [ext:clang_vla]: the bytes of an element of a variable length array */
Expression RangeForRules::element_size(Location at, Type element)
{
    Type size = Type::fundamental(context.size_type());
    if (element.is_variably_sized())
        return {new (context) VariableSizeNode(at, size, element)};
    return {new (context) LiteralExpression(
        at, size, context.layout(element)->size, LiteralCategory::Integer)};
}

/* /1.3.1: "if the for-range-initializer is an expression of array type R,
   begin-expr and end-expr are range and range + N, respectively, where N
   is the array bound.  If R is an array of unknown bound or an array of
   incomplete type, the program is ill-formed" */
Checked RangeForRules::array_ends(Expression object, ArrayType array)
{
    if (!array.is_variable() && !array.has_bound())
        return context.ill_formed(where, "stmt.ranged",
                                  "cannot use incomplete type '{}' as a "
                                  "range",
                                  object.type());
    ExpressionRules expressions(context);
    if (array.is_variable()) {
        /* [ext:clang_vla]: N is the run-time count of elements */
        Type size = Type::fundamental(context.size_type());
        Expression whole =
            new (context) VariableSizeNode(where, size, object.type());
        Type element = array.element();
        Expression each = element_size(where, element);
        auto count = expressions.binary_values(where, BinaryOperator::Divide,
                                               whole, each);
        if (!count)
            return count.failure();
        return ends(object,
                    expressions.binary_values(where, BinaryOperator::Add,
                                              named(*range), *count));
    }
    Expression bound = new (context)
        LiteralExpression(where, Type::fundamental(context.size_type()),
                          array.bound(), LiteralCategory::Integer);
    return ends(object, expressions.binary_values(where, BinaryOperator::Add,
                                                  named(*range), bound));
}

/* /1.3.2: "if the for-range-initializer is an expression of class type C,
   the unqualified-ids begin and end are looked up in the scope of C as if
   by class member access lookup, and if both find at least one
   declaration, begin-expr and end-expr are range.begin() and range.end(),
   respectively" */
Analysed<RangeForRules::MemberEnds> RangeForRules::member_ends(Class c)
{
    if (looked_up)
        return *looked_up;
    MemberLookupRules members(context);
    auto begins = members.lookup(c, context.name_of("begin"), where);
    if (!begins)
        return begins.failure();
    auto finishes = members.lookup(c, context.name_of("end"), where);
    if (!finishes)
        return finishes.failure();
    looked_up = MemberEnds{.begin = begins->found, .end = finishes->found};
    return *looked_up;
}

Checked RangeForRules::class_ends(Expression object, Class c)
{
    auto found = member_ends(c);
    if (!found)
        return found.failure();
    if (!found->both())
        return associated_ends(object);
    auto made = member_end(context.name_of("begin"), found->begin);
    if (!made)
        return made.failure();
    return ends(made, member_end(context.name_of("end"), found->end));
}

/* [temp.dep.expr]/3, [dcl.spec.auto]/12: in a member of the current
   instantiation, a call of a begin() or end() of a dependent return type,
   or one deduced from a templated body, is type-dependent, and so is what
   the statement declares */
Analysed<bool> RangeForRules::ends_wait(Expression initializer)
{
    if (initializer.is_type_dependent() ||
        (awaits && context.coroutine.templated))
        return true;
    /* (the initializer_list deduced from a braced-init-list is as dependent
       as its elements) */
    if (initializer.kind() == ExpressionKind::BracedList) {
        for (Expression clause : initializer.arguments())
            if (clause.kind() != ExpressionKind::BracedList &&
                context.is_dependent(TemplateArgument::of_type(clause.type())))
                return true;
        return false;
    }
    auto c = initializer.type().as_class();
    if (!c || !c->is_pattern())
        return false;
    auto found = member_ends(*c);
    if (!found)
        return found.failure();
    /* otherwise begin(range), a dependent call: its argument is of the
       current instantiation ([temp.dep]/2); or a dependent base has the
       member not found ([temp.dep.type]/6) */
    if (!found->both())
        return true;
    bool waits = false;
    for (LookupResult end : {found->begin, found->end})
        for (sema2::Declaration d : end) {
            Optional<Function> f = d.as_function();
            if (auto t = d.as_template(); t && t->pattern())
                f = t->pattern()->as_function();
            /* ([namespace.udecl]/20: what a dependent base has of it) */
            waits = waits || d.as_base_using();
            if (!f || !f->is_templated())
                continue;
            /* ([temp.dep.type]/9: a class of the current instantiation is
               dependent too, its operators the instantiation's) */
            Type returns = f->return_type();
            if (auto reference = returns.as_reference())
                returns = reference->referred();
            auto of = returns.unqualified().as_class();
            waits = waits || f->has_undeduced_return() ||
                    returns.is_dependent() || (of && of->is_pattern());
        }
    return waits;
}

Analysed<Expression> RangeForRules::member_end(Name name, LookupResult found)
{
    for (sema2::Declaration d : found)
        if (!d.as_function() && !d.as_template())
            return context.not_yet(where, "stmt.ranged",
                                   "a begin or end member that is no "
                                   "function");
    ScratchFrame<Expression> arguments(context.scratch);
    ScratchFrame<SyntaxElement> written(context.scratch);
    return ExpressionRules(context).member_function_call(
        SyntaxElement(), where, name, named(*range), found, arguments, written,
        where);
}

/* /1.3.3: "otherwise, begin-expr and end-expr are begin(range) and
   end(range), respectively, where begin and end are looked up in the
   associated namespaces.  [Note 1: Ordinary unqualified lookup is not
   performed. — end note]" */
Checked RangeForRules::associated_ends(Expression object)
{
    Type type = object.type();
    /* (a pointer's or an array's associated entities are its class's) */
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(named(*range));
    bool viable = type.is_dependent() ||
                  ArgumentDependentLookup(context, context.name_of("begin"),
                                          LookupResult(), arguments)
                      .next();
    if (!viable)
        return context.ill_formed(where, "stmt.ranged",
                                  "invalid range expression of type '{}'; no "
                                  "viable 'begin' function available",
                                  type);
    auto made = associated_end(context.name_of("begin"));
    if (!made)
        return made.failure();
    return ends(made, associated_end(context.name_of("end")));
}

Analysed<Expression> RangeForRules::associated_end(Name name)
{
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(named(*range));
    ScratchFrame<SyntaxElement> written(context.scratch);
    return ExpressionRules(context).named_call(
        SyntaxElement(), where, name, LookupResult(), true, arguments, written);
}

/* the variables begin and end, `begin != end` and `++begin` */
Checked RangeForRules::ends(Analysed<Expression> begin_expr,
                            Analysed<Expression> end_expr)
{
    if (!begin_expr)
        return begin_expr.failure();
    if (!end_expr)
        return end_expr.failure();
    if (awaits)
        begin_expr = CoroutineRules(context, where).await_value(*begin_expr);
    if (!begin_expr)
        return begin_expr.failure();
    auto made_first = exposition(*begin_expr, Type::placeholder());
    if (!made_first)
        return made_first.failure();
    first = *made_first;
    auto made_last = exposition(*end_expr, Type::placeholder());
    if (!made_last)
        return made_last.failure();
    last = *made_last;
    ExpressionRules expressions(context);
    auto differ = expressions.binary_values(where, BinaryOperator::NotEqual,
                                            named(*first), named(*last));
    if (!differ)
        return differ.failure();
    auto tested = expressions.contextually_converted(where, *differ);
    if (!tested)
        return tested.failure();
    if (!*tested)
        return context.ill_formed(where, "conv",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  differ->type());
    condition = **tested;
    auto next = expressions.increment_values(where, 0, named(*first));
    if (next && awaits)
        next = CoroutineRules(context, where).await_value(*next);
    if (!next)
        return next.failure();
    increment = *next;
    return done;
}

Analysed<Variable> RangeForRules::element(const NamedDeclaration &declared)
{
    auto designated = ExpressionRules(context).address_or_indirection(
        where, true, named(*first));
    if (!designated)
        return designated.failure();
    DeclarationRules declarations(context);
    return VariableRules(declarations)
        .initialized_variable(declared, *designated);
}

Checked RangeForRules::bindings(Location at, Type declared,
                                const ScratchFrame<BoundName> &names)
{
    auto designated = ExpressionRules(context).address_or_indirection(
        where, true, named(*first));
    if (!designated)
        return designated.failure();
    return StructuredBindingRules(context).bind(
        at, declared, *designated,
        {.duration = StorageDuration::Automatic,
         .constexpr_ = false,
         .internal = false,
         .defined = true},
        names);
}

Statement RangeForRules::statement(Location at, Optional<Statement> init,
                                   Statement body)
{
    ScratchFrame<Variable> variables(context.scratch);
    for (sema2::Declaration member : context.scope().members_after(none_value))
        if (auto variable = member.as_variable())
            variables.append(*variable);
    Statement declared =
        new (context) DeclarationNode(variables[0].where(), variables);
    ScratchFrame<Statement> iteration(context.scratch);
    iteration.append(declared);
    iteration.append(body);
    Statement iterated = new (context) CompoundNode(body.where(), iteration);
    Statement loop = new (context) LoopNode(StatementKind::For, at, none_value,
                                            condition, increment, iterated);
    ScratchFrame<Variable> exposed(context.scratch);
    exposed.append(*range);
    exposed.append(*first);
    exposed.append(*last);
    Statement hidden = new (context) DeclarationNode(where, exposed);
    ScratchFrame<Statement> statements(context.scratch);
    if (init)
        statements.append(*init);
    statements.append(hidden);
    statements.append(loop);
    return new (context) CompoundNode(at, statements);
}

} // namespace cplusplus::sema2
