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
Analysed<Optional<Expression>> ExpressionRules::overloaded_operator(
    Location at, PreprocessingOpOrPunc op, Expression left,
    Optional<Expression> right, Optional<DeclarationIndex> before)
{
    PreprocessingOpOrPunc primary = preprocessing_op_or_punc_primary(op);
    bool class_operand =
        left.type().as_class() || (right && right->type().as_class());
    bool comparison = true;
    switch (primary) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::Spaceship:
        if (class_operand)
            return context.not_yet(at, "over.match.oper",
                                   "a comparison of an operand of class type");
        break;
    default:
        comparison = false;
        break;
    }
    Name name = Name::operator_of(primary);
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(left);
    if (right)
        operands.append(*right);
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
    if (before)
        unqualified = unqualified.declared_before(*before);
    ArgumentDependentLookup dependent(context, name, unqualified, operands,
                                      !simple_assignment);
    OverloadResolution resolution(context, at, name, operands);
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
    if (!resolution.has_candidates() && class_operand)
        return Optional<Expression>();
    /* [over.built]: of enumerations, the built-in candidates take the
       operands too, promoted; a function that takes both as they are is
       better than any of them */
    if (!class_operand) {
        auto taken = resolution.operands_taken();
        if (!taken)
            return taken.failure();
        /* (a scoped enumeration is no built-in operator's but a
           comparison's, [over.built]) */
        bool scoped =
            left.type().unqualified().is_scoped_enumeration() ||
            (right && right->type().unqualified().is_scoped_enumeration());
        if (*taken == OverloadResolution::Taken::Converted &&
            (comparison || !scoped))
            return context.not_yet(at, "over.match.oper",
                                   "an operator function that converts its "
                                   "enumeration operands");
        if (*taken == OverloadResolution::Taken::Not) {
            if (!comparison)
                return Optional<Expression>();
            if (Checked checked =
                    no_rewritten_comparison(at, primary, left, *right, before);
                !checked)
                return checked.failure();
            return Optional<Expression>();
        }
    }
    /* /9: with no viable candidate, a unary & is the built-in one of any operand */
    if (primary == PreprocessingOpOrPunc::Ampersand && !right) {
        auto viable = resolution.any_viable();
        if (!viable)
            return viable.failure();
        if (!*viable)
            return Optional<Expression>();
    }
    ScratchFrame<ConversionSequence> sequences(context.scratch);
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
        auto passed = pass_arguments(SyntaxElement(), at, parameters, rest,
                                     written, sequences, 1, &converted);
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
            context, at,
            new (context) MemberCall(at, *best, pointer, converted), *best);
    }
    /* "Otherwise, if a non-member function is selected, the expression is
       interpreted as operator @ ( x , y )" */
    auto passed = pass_arguments(SyntaxElement(), at, parameters, operands,
                                 written, sequences, 0, &converted);
    if (!passed)
        return passed.failure();
    return called_operator(
        context, at, new (context) CallExpression(at, *best, converted), *best);
}

/* [over.match.oper]/3.4: "The rewritten candidate set" of a comparison of
   enumerations no function takes as written: x == y as y == x, x != y by
   an operator==, a relational operator by an operator<=>; one that is
   there is refused */
Checked
ExpressionRules::no_rewritten_comparison(Location at, PreprocessingOpOrPunc op,
                                         Expression left, Expression right,
                                         Optional<DeclarationIndex> before)
{
    if (op == PreprocessingOpOrPunc::Spaceship || reversed_comparison)
        return done;
    PreprocessingOpOrPunc by = PreprocessingOpOrPunc::Spaceship;
    if (op == PreprocessingOpOrPunc::EqualEqual ||
        op == PreprocessingOpOrPunc::ExclamationEqual)
        by = PreprocessingOpOrPunc::EqualEqual;
    Analysed<Optional<Expression>> found = Optional<Expression>();
    if (op != PreprocessingOpOrPunc::EqualEqual)
        found = overloaded_operator(at, by, left, right, before);
    if (!found)
        return found.failure();
    if (!*found && !(left.type().unqualified() == right.type().unqualified())) {
        Restore<bool> once(reversed_comparison, true);
        found = overloaded_operator(at, by, right, left, before);
        if (!found)
            return found.failure();
    }
    if (*found)
        return context.not_yet(at, "over.match.oper",
                               "a rewritten comparison of enumerations");
    return done;
}

/* [over.inc]/1: "The user-defined function called operator++ implements
   the prefix and postfix ++ operator. ... When the postfix increment is
   called as a result of using the ++ operator, the int argument will have
   value zero." (`how`: DependentForm::Increment's bits) */
Analysed<Optional<Expression>>
ExpressionRules::increment_operator(Location at, uint8_t how,
                                    Expression operand,
                                    Optional<DeclarationIndex> before)
{
    PreprocessingOpOrPunc op = PreprocessingOpOrPunc::MinusMinus;
    if ((how & 1) == 0)
        op = PreprocessingOpOrPunc::PlusPlus;
    Optional<Expression> zero;
    if (how & 2)
        zero = Expression(new (context) LiteralExpression(
            at, Type::fundamental(FundamentalType::Int), 0,
            LiteralCategory::Integer));
    return overloaded_operator(at, op, operand, zero, before);
}

/* [over.match.oper]/2: "If either operand has a type that is a class or
   an enumeration, a user-defined operator function might be declared that
   implements this operator" */
bool ExpressionRules::may_overload(Expression operand)
{
    return operand.type().as_class() || operand.type().as_enumeration();
}

Analysed<Optional<Expression>> ExpressionRules::instantiated_operator(
    Location at, DependentForm form, uint8_t op,
    const ScratchFrame<Expression> &operands, Optional<DeclarationIndex> before)
{
    PreprocessingOpOrPunc token = PreprocessingOpOrPunc::Comma;
    switch (form) {
    case DependentForm::Binary:
        token = binary_token(static_cast<BinaryOperator>(op));
        break;
    case DependentForm::Unary:
        token = unary_token(static_cast<UnaryOperator>(op));
        break;
    case DependentForm::Assignment:
        token = assignment_token(op);
        break;
    case DependentForm::Logical:
        token = PreprocessingOpOrPunc::BarBar;
        if (op != 0)
            token = PreprocessingOpOrPunc::AmpersandAmpersand;
        break;
    case DependentForm::AddressOf:
        token = PreprocessingOpOrPunc::Ampersand;
        break;
    case DependentForm::Indirection:
        token = PreprocessingOpOrPunc::Star;
        break;
    case DependentForm::Comma:
        break;
    case DependentForm::Increment:
        return increment_operator(at, op, operands[0], before);
    default:
        return Optional<Expression>();
    }
    Optional<Expression> right;
    if (operands.size() == 2)
        right = operands[1];
    return overloaded_operator(at, token, operands[0], right, before);
}

} // namespace cplusplus::sema2
