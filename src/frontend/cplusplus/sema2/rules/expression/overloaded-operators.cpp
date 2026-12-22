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
#include "../overload/built-in-candidates.h"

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

/* [over.match.oper]/3.2: "However, if no operand has a class type, only
   those non-member functions in the lookup set that have a first parameter
   of type T1 or 'reference to cv T1', when T1 is an enumeration type, or
   (if there is a right operand) a second parameter of type T2 or
   'reference to cv T2', when T2 is an enumeration type, are candidate
   functions" */
static bool of_enumeration_operand(Function f,
                                   const ScratchFrame<Expression> &operands)
{
    for (Expression operand : operands)
        if (operand.type().as_class())
            return true;
    uint32_t i = 0;
    for (Parameter parameter : f.parameters()) {
        if (i == operands.size())
            break;
        Type operand = operands[i++].type().unqualified();
        Type type = parameter.type;
        if (auto reference = type.as_reference())
            type = reference->referred();
        if (operand.is_enumeration() && type.unqualified() == operand)
            return true;
    }
    return false;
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
        if (*candidate && of_enumeration_operand(**candidate, operands))
            resolution.consider(**candidate);
        return done;
    }
    if (of_enumeration_operand(*d.as_function(), operands))
        resolution.consider(*d.as_function());
    return done;
}

/* [expr.rel], [expr.eq], [expr.spaceship] */
static bool is_comparison(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::Spaceship:
        return true;
    default:
        return false;
    }
}

/* [over.ass]: = and the compound assignment operators */
static bool assigns(PreprocessingOpOrPunc op)
{
    if (op == PreprocessingOpOrPunc::Equal)
        return true;
    switch (op) {
    case PreprocessingOpOrPunc::PlusEqual:
    case PreprocessingOpOrPunc::MinusEqual:
    case PreprocessingOpOrPunc::StarEqual:
    case PreprocessingOpOrPunc::SlashEqual:
    case PreprocessingOpOrPunc::PercentEqual:
    case PreprocessingOpOrPunc::CaretEqual:
    case PreprocessingOpOrPunc::AmpersandEqual:
    case PreprocessingOpOrPunc::BarEqual:
    case PreprocessingOpOrPunc::LessLessEqual:
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return true;
    default:
        return false;
    }
}

/* the type a built-in candidate's parameter has for the operand, by the
   integral promotions; void when none takes it (a scoped enumeration) */
static Type built_in_operand(Context &context, Expression operand)
{
    Type type = operand.type().unqualified();
    if (type.is_scoped_enumeration())
        return Type::fundamental(FundamentalType::Void);
    if (type.is_integral() || type.is_enumeration())
        return Type::fundamental(ConversionRules(context).promoted(operand));
    return type;
}

/* [over.built]: the parameter types of the built-in candidate that converts
   the operands least, none of them of class type; void when none takes
   them.  Arithmetic operands are promoted (/12 and after), two of one
   enumeration type compared as they are (/18); no candidate assigns to an
   enumeration but = (/21, /22, /24), whose operator functions are a
   class's members */
std::array<Type, 2>
ExpressionRules::built_in_operands(PreprocessingOpOrPunc op, Expression left,
                                   Optional<Expression> right)
{
    Type nothing = Type::fundamental(FundamentalType::Void);
    std::array<Type, 2> types{nothing, nothing};
    Type x = left.type().unqualified();
    if (is_comparison(op) && right && x == right->type().unqualified())
        return {x, x};
    if (assigns(op) || op == PreprocessingOpOrPunc::PlusPlus ||
        op == PreprocessingOpOrPunc::MinusMinus ||
        op == PreprocessingOpOrPunc::Comma ||
        (op == PreprocessingOpOrPunc::Ampersand && !right))
        return types;
    types[0] = built_in_operand(context, left);
    if (!right)
        return types;
    types[1] = built_in_operand(context, *right);
    if (types[1].is_void())
        types[0] = nothing;
    return types;
}

/* [over.match.oper]/3.4: the rewritten candidates of a comparison, those
   of operator== and operator<=>, for
   an operand of enumeration type and one of another type (of two of the
   same type the built-in candidate, not rewritten, is as good) */
Checked ExpressionRules::no_rewritten_candidate(
    Location at, const ScratchFrame<Expression> &operands)
{
    for (PreprocessingOpOrPunc op : {PreprocessingOpOrPunc::EqualEqual,
                                     PreprocessingOpOrPunc::Spaceship}) {
        Name name = Name::operator_of(op);
        auto unqualified = operator_lookup(at, name);
        if (!unqualified)
            return unqualified.failure();
        ArgumentDependentLookup dependent(context, name, *unqualified, operands,
                                          true);
        OverloadResolution rewritten(context, at, name, operands);
        if (Checked considered = consider_operators(rewritten, *unqualified,
                                                    dependent, operands);
            !considered)
            return considered.failure();
        bool members = false;
        for (Expression operand : operands)
            if (auto c = operand.type().as_class()) {
                auto found = MemberLookupRules(context).lookup(*c, name, at);
                if (!found)
                    return found.failure();
                members = members || !found->found.empty();
            }
        if (rewritten.has_candidates() || members)
            return context.not_yet(at, "over.match.oper",
                                   "a rewritten comparison");
    }
    return done;
}

/* [over.match.oper]/3.2: the unqualified lookup of operator `name`,
   member functions ignored */
Analysed<LookupResult> ExpressionRules::operator_lookup(Location at, Name name)
{
    LookupResult unqualified;
    bool simple_assignment =
        name.operator_token() == PreprocessingOpOrPunc::Equal;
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
    return unqualified;
}

/* [over.match.oper]/3.2: the non-member candidates of an operator:
   `unqualified` and those of argument-dependent lookup */
Checked
ExpressionRules::consider_operators(OverloadResolution &resolution,
                                    const LookupResult &unqualified,
                                    ArgumentDependentLookup &dependent,
                                    const ScratchFrame<Expression> &operands)
{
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
    return done;
}

/* `operand` is of a class with conversion functions */
bool ExpressionRules::has_conversions(Expression operand)
{
    auto c = operand.type().as_class();
    if (!c)
        return false;
    OwnedArray<Declaration> found;
    return UserConversionRules(context, false).visible(*c, found) &&
           !found.empty();
}

Checked ExpressionRules::built_in_converted(Location at,
                                            PreprocessingOpOrPunc op,
                                            Expression &left,
                                            Optional<Expression> &right)
{
    if (!has_conversions(left) && !(right && has_conversions(*right)))
        return done;
    PreprocessingOpOrPunc primary = preprocessing_op_or_punc_primary(op);
    BuiltInCandidates candidates(context, primary, left, right);
    auto chosen = candidates.best();
    if (!chosen)
        return chosen.failure();
    if (chosen->types[0].is_void())
        return done;
    const char *spelling = preprocessing_op_or_punc_spelling(primary);
    if (chosen->ambiguous && right)
        return context.ill_formed(
            at, "over.match.best",
            "use of overloaded operator '{}' is ambiguous (with operand "
            "types '{}' and '{}')",
            spelling, left.type(), right->type());
    if (chosen->ambiguous)
        return context.ill_formed(
            at, "over.match.best",
            "use of overloaded operator '{}' is ambiguous (operand type "
            "'{}')",
            spelling, left.type());
    auto first = candidates.converted(*chosen, left, true);
    if (!first)
        return first.failure();
    if (right) {
        auto second = candidates.converted(*chosen, *right, false);
        if (!second)
            return second.failure();
        right = *second;
    }
    left = *first;
    return done;
}

Checked ExpressionRules::built_in_converted(Location at,
                                            PreprocessingOpOrPunc op,
                                            Expression &left, Expression &right)
{
    Optional<Expression> second = right;
    Checked converted = built_in_converted(at, op, left, second);
    right = *second;
    return converted;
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
   function").  The built-in candidates ([over.built]) take a class operand
   its conversion functions convert (BuiltInCandidates), and one of
   enumeration type (built_in_operands): the best of them competes.  None is
   the result when it is chosen, or there is no candidate at all, and the
   built-in operator's rules say why the operands are invalid.  The rewritten
   candidates of the comparisons (/3.4) are not here yet */
Analysed<Optional<Expression>>
ExpressionRules::overloaded_operator(Location at, PreprocessingOpOrPunc op,
                                     Expression left,
                                     Optional<Expression> right)
{
    PreprocessingOpOrPunc primary = preprocessing_op_or_punc_primary(op);
    bool of_class =
        left.type().as_class() || (right && right->type().as_class());
    Name name = Name::operator_of(primary);
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(left);
    if (right)
        operands.append(*right);
    /* [temp.inst]/2: the members and bases of an operand's class */
    for (Expression operand : operands)
        if (auto c = operand.type().as_class())
            if (Checked made = TemplateRules(context).complete(*c); !made)
                return made.failure();
    LookupResult members;
    if (auto c = left.type().as_class()) {
        auto found = MemberLookupRules(context).lookup(*c, name, at);
        if (!found)
            return found.failure();
        members = found->found;
    }
    auto unqualified = operator_lookup(at, name);
    if (!unqualified)
        return unqualified.failure();
    ArgumentDependentLookup dependent(context, name, *unqualified, operands,
                                      primary != PreprocessingOpOrPunc::Equal);
    OverloadResolution resolution(context, at, name, operands);
    resolution.operands();
    for (Declaration d : members) {
        if (!d.as_function())
            return context.not_yet(at, "temp.over",
                                   "an operator function template");
        resolution.consider(*d.as_function());
    }
    if (Checked considered =
            consider_operators(resolution, *unqualified, dependent, operands);
        !considered)
        return considered.failure();
    if (is_comparison(primary) && right &&
        (of_class ||
         !(left.type().unqualified() == right->type().unqualified())))
        if (Checked none = no_rewritten_candidate(at, operands); !none)
            return none.failure();
    if (!resolution.has_candidates())
        return Optional<Expression>();
    if (of_class && is_comparison(primary))
        return context.not_yet(at, "over.match.oper",
                               "a comparison of an operand of class type");
    /* (12: "If the operator is the operator ,, the unary operator &, or
       the operator ->, and there are no viable functions, then the
       operator is assumed to be the built-in operator") */
    if (!of_class || primary == PreprocessingOpOrPunc::Comma ||
        (primary == PreprocessingOpOrPunc::Ampersand && !right))
        resolution.built_in(built_in_operands(primary, left, right));
    else if (has_conversions(left) || (right && has_conversions(*right))) {
        auto built_in = BuiltInCandidates(context, primary, left, right).best();
        if (!built_in)
            return built_in.failure();
        resolution.built_in(built_in->types);
    }
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    auto chosen = resolution.best_operator(sequences);
    if (!chosen)
        return chosen.failure();
    Optional<Function> best = *chosen;
    if (!best)
        return Optional<Expression>();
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
        if (Checked checked = AccessRules(context).accessible(
                at, *best, *left.type().as_class());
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
            new (context) MemberCall(at, *best, pointer, converted, false,
                                     is_assignment_operator(primary)),
            *best);
    }
    /* "Otherwise, if a non-member function is selected, the expression is
       interpreted as operator @ ( x , y )" */
    auto passed = pass_arguments(SyntaxElement(), at, parameters, operands,
                                 written, sequences, 0, &converted);
    if (!passed)
        return passed.failure();
    return called_operator(context, at,
                           new (context)
                               CallExpression(at, *best, converted,
                                              is_assignment_operator(primary)),
                           *best);
}

} // namespace cplusplus::sema2
