/*
 * overloaded-operators.cpp: [over.match.oper] an operator of an operand
 * of class type, as a call of the operator function overload resolution
 * chooses ([over.unary], [over.binary], [over.ass]).
 */
#include "constant-expression.h"
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../basic/argument-dependent-lookup.h"
#include "../basic/name-lookup.h"
#include "../class/access.h"
#include "../class/member-lookup.h"
#include "../overload/overload-resolution.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* [expr.const]/13: an overloaded operator's call may be immediate */
static Analysed<Optional<Expression>>
called_operator(Context &context, Location at, Expression call, Function f)
{
    if (f.constexpr_kind() != ConstexprKind::Consteval)
        return Optional<Expression>(call);
    auto value = ConstantExpressionRules(context).immediate(at, call, f);
    if (!value)
        return value.failure();
    return Optional<Expression>(*value);
}

/* [over.match.oper]/3.2: a non-member candidate: a function, or
   ([temp.over]/1) a template's specialization of the operands */
Checked
ExpressionRules::consider_operator(OverloadResolution &resolution,
                                   TemplateRules &templates, Declaration d,
                                   const ScratchFrame<Expression> &operands)
{
    if (auto t = d.as_template()) {
        auto candidate = templates.call_candidate(*t, operands);
        if (!candidate)
            return candidate.failure();
        if (*candidate)
            resolution.consider(**candidate);
        return done;
    }
    resolution.consider(*d.as_function());
    return done;
}

/* whether the unqualified lookup of operator@ of the operands finds a
   function */
Analysed<bool>
ExpressionRules::has_operator_function(SyntaxElement at,
                                       PreprocessingOpOrPunc op,
                                       const ScratchFrame<Expression> &operands)
{
    Name name = Name::operator_of(op);
    auto found = NameLookup(context).unqualified(name, at);
    if (!found)
        return found.failure();
    if (found->first())
        return true;
    ArgumentDependentLookup dependent(context, name, *found, operands, true);
    return static_cast<bool>(dependent.next());
}

/* [over.match.oper]/3: "If T1 is a complete class type or a class
   currently being defined, the set of member candidates is the result of
   the qualified lookup of T1::operator@ ([over.call.func]); otherwise,
   the set of member candidates is empty."  The non-member candidates are
   "the result of the unqualified lookup of operator@ in the context of
   the expression according to the usual rules for name lookup in
   unqualified function calls ([basic.lookup.argdep]) except that all
   member functions are ignored" (of simple assignment, none: [over.ass]/1
   "A simple assignment operator function shall be a non-static member
   function").  The built-in candidates ([over.built]) take no class
   operand, and sema2 has no conversion function that could make one:
   with no candidate the result is none, and the built-in operator's rules
   say why the operands are invalid.  The rewritten candidates of the
   comparisons (/3.4) are not here yet */
Analysed<Optional<Expression>>
ExpressionRules::overloaded_operator(SyntaxElement at, PreprocessingOpOrPunc op,
                                     Expression left,
                                     Optional<Expression> right)
{
    /* (co_await has no punctuator) */
    PreprocessingOpOrPunc primary = op;
    if (op != PreprocessingOpOrPunc::Count)
        primary = preprocessing_op_or_punc_primary(op);
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(left);
    if (right)
        operands.append(*right);
    /* (the rewritten candidates of a comparison: of enumerations, whether
       there are any is known) */
    Optional<PreprocessingOpOrPunc> rewritten;
    switch (primary) {
    case PreprocessingOpOrPunc::ExclamationEqual:
        rewritten = PreprocessingOpOrPunc::EqualEqual;
        break;
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
        rewritten = PreprocessingOpOrPunc::Spaceship;
        break;
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::Spaceship:
        rewritten = primary;
        break;
    default:
        break;
    }
    if (rewritten) {
        bool of_class = left.type().as_class() || right->type().as_class();
        Analysed<bool> any(of_class);
        if (!of_class)
            any = has_operator_function(at, primary, operands);
        if (any && !*any)
            any = has_operator_function(at, *rewritten, operands);
        if (!any)
            return any.failure();
        if (*any)
            return context.not_yet(at, "over.match.oper",
                                   "a comparison of an operand of class type");
        return Optional<Expression>();
    }
    Name name = Name::operator_of(primary);
    LookupResult members;
    if (auto c = left.type().as_class()) {
        auto found = MemberLookupRules(context).lookup(*c, name, at);
        if (!found)
            return found.failure();
        members = found->found;
    }
    LookupResult unqualified;
    bool simple_assignment = primary == PreprocessingOpOrPunc::Equal;
    if (!simple_assignment) {
        auto found = NameLookup(context).unqualified(name, at);
        if (!found)
            return found.failure();
        unqualified = *found;
    }
    /* (member functions ignored: looked up again from the namespace
       around the classes that declare them) */
    bool members_found = false;
    for (Declaration d : unqualified)
        members_found =
            members_found || (d.as_function() && d.as_function()->member_of());
    if (members_found) {
        Scope outer = context.scope();
        while (outer.kind() != ScopeKind::Namespace && outer.enclosing())
            outer = *outer.enclosing();
        EnteredScope around(context, outer);
        auto found = NameLookup(context).unqualified(name, at);
        if (!found)
            return found.failure();
        unqualified = *found;
    }
    ArgumentDependentLookup dependent(context, name, unqualified, operands,
                                      !simple_assignment);
    OverloadResolution resolution(context, context.location(at), name,
                                  operands);
    resolution.operands();
    for (Declaration d : members) {
        if (!d.as_function())
            return context.not_yet(at, "temp.over",
                                   "an operator function template");
        resolution.consider(*d.as_function());
    }
    TemplateRules templates(context);
    for (Declaration d : unqualified) {
        if (Checked considered =
                consider_operator(resolution, templates, d, operands);
            !considered)
            return considered.failure();
    }
    while (Optional<Declaration> d = dependent.next()) {
        if (Checked considered =
                consider_operator(resolution, templates, *d, operands);
            !considered)
            return considered.failure();
    }
    if (!resolution.has_candidates())
        return Optional<Expression>();
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    /* /9: the built-in operator, when no function is viable and it takes
       the operands: a unary & of any, another of no class operand */
    bool built_in = true;
    for (Expression operand : operands)
        built_in = built_in && !operand.type().as_class();
    /* ([expr.await]/3: "If no viable functions are found, o is a.") */
    built_in = built_in ||
               (primary == PreprocessingOpOrPunc::Ampersand && !right) ||
               primary == PreprocessingOpOrPunc::Count;
    if (built_in) {
        auto viable = resolution.any_viable();
        if (!viable)
            return viable.failure();
        if (!*viable)
            return Optional<Expression>();
    }
    auto best = resolution.best_viable_function(sequences);
    if (!best)
        return best.failure();
    if (best->constexpr_kind() == ConstexprKind::Consteval)
        return context.not_yet(at, "expr.const", "an immediate invocation");
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    /* (an operator function has no ellipsis, [over.oper]/8: nothing is
       reported at an argument as written) */
    ScratchFrame<SyntaxElement> written(context.scratch);
    /* (a member's arguments: the operands after the object) */
    ScratchFrame<Expression> rest(context.scratch);
    if (right)
        rest.append(*right);
    ScratchFrame<Expression> converted(context.scratch);
    /* [over.binary]/1: "If a member function is selected, the expression
       is interpreted as x . operator @ ( y )": the first operand is the
       object, the rest its arguments */
    if (best->member_of()) {
        if (Checked checked = AccessRules(context).accessible(at, *best);
            !checked)
            return checked.failure();
        auto passed = pass_arguments(at, parameters, rest, written, sequences,
                                     1, &converted);
        if (!passed)
            return passed.failure();
        Expression object = left;
        /* [class.temporary]/2: a class prvalue's member is called on its
           materialized temporary */
        if (object.category() == ValueCategory::Prvalue)
            object = new (context) Materialize(object);
        object = to_member_class(object, *best);
        Expression pointer = new (context) AddressOf(object.where(), object);
        return called_operator(
            context, context.location(at),
            new (context) MemberCall(at, *best, pointer, converted), *best);
    }
    /* "Otherwise, if a non-member function is selected, the expression is
       interpreted as operator @ ( x , y )" */
    auto passed = pass_arguments(at, parameters, operands, written, sequences,
                                 0, &converted);
    if (!passed)
        return passed.failure();
    return called_operator(context, context.location(at),
                           new (context) CallExpression(at, *best, converted),
                           *best);
}

} // namespace cplusplus::sema2
