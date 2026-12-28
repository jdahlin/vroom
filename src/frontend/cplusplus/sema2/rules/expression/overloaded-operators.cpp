/*
 * overloaded-operators.cpp: [over.match.oper] an operator of an operand
 * of class type, as a call of the operator function overload resolution
 * chooses ([over.unary], [over.binary], [over.ass]).
 */
#include "../overload/enable-if.h"
#include "constant-expression.h"
#include "decltype-operand.h"
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../basic/argument-dependent-lookup.h"
#include "../basic/name-lookup.h"
#include "../class/access.h"
#include "../class/member-lookup.h"
#include "../class/special-members.h"
#include "../overload/candidate-functions.h"
#include "../overload/overload-resolution.h"
#include "../template/templates.h"
#include "../overload/built-in-candidates.h"

namespace cplusplus::sema2
{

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
        Type operand = operands[i++].type();
        Type type = parameter.type.without_reference();
        /* (neither unqualified before it is one: an array's needs the
           context) */
        if (operand.is_enumeration() && type.is_enumeration() &&
            type.unqualified() == operand.unqualified())
            return true;
    }
    return false;
}

/* two operator functions or function templates of the same parameters */
static bool corresponds(TemplateRules &templates, Declaration a, Declaration b)
{
    auto t = a.as_template();
    auto u = b.as_template();
    if (static_cast<bool>(t) != static_cast<bool>(u))
        return false;
    if (t && templates.equivalent_parameters(*t, *u) != Equivalence::Same)
        return false;
    Optional<Function> f = a.as_function();
    Optional<Function> g = b.as_function();
    if (t && t->pattern())
        f = t->pattern()->as_function();
    if (u && u->pattern())
        g = u->pattern()->as_function();
    if (!f || !g || !(f->object_qualifiers() == g->object_qualifiers()))
        return false;
    ParameterList x = f->parameters();
    ParameterList y = g->parameters();
    if (x.size() != y.size())
        return false;
    bool same = true;
    auto other = y.begin();
    for (Parameter parameter : x) {
        same = same && templates.equivalent(parameter.type, (*other).type) ==
                           Equivalence::Same;
        ++other;
    }
    return same;
}

static Context::SearchedWith
searched_by_operator(Context &context, CheckedSpan<const Expression> operands)
{
    return ArgumentDependentLookup::searched_operands(
        ArgumentDependentLookup::told_operands(context, operands),
        operands.size());
}

/* [impl.clang] (P2468, which clang applies in C++20 too): an operator== is
   no candidate with reversed parameters when an operator!= of the same
   parameters is declared where it is */
static bool matched_by_not_equal(Context &context, TemplateRules &templates,
                                 Declaration equal,
                                 CheckedSpan<const Expression> operands)
{
    /* (one of the same parameters is viable for the same operands) */
    Context::Searching searching;
    if (context.watch())
        searching =
            context.searching_with(searched_by_operator(context, operands));
    Restore<Context::Searching> searched(context.searching, searching);
    Name name = Name::operator_of(PreprocessingOpOrPunc::ExclamationEqual);
    const JudgedCandidate judged(context, equal);
    bool matched = false;
    for (Declaration d : context.lookup_in(equal.scope(), name))
        if (corresponds(templates, equal, d)) {
            context.uses(d);
            matched = true;
        }
    return matched;
}

/* [over.match.oper]/3: a candidate `d` of the operator in the form
   `form` (rewritten, or of the operands reversed: `operands` are in the
   order of its parameters): a function, or ([temp.over]/1) a template's
   specialization of the operands */
Checked ExpressionRules::consider_operator(OverloadResolution &resolution,
                                           TemplateRules &templates,
                                           Declaration d, OperatorForm form,
                                           const OperandOrder &operands,
                                           Optional<Declaration> introduction)
{
    if (d.as_template() && !resolution.deduces_templates())
        return done;
    /* (a member's object is the first operand: [temp.deduct.call] of the
       others) */
    bool member = static_cast<bool>(form.of);
    Optional<Expression> object;
    if (member)
        object = operands.all[0];
    auto candidate =
        CandidateFunctions(context, operands.arguments(member), object).of(d);
    if (!candidate)
        return candidate.failure();
    Optional<Function> f = *candidate;
    if (!f || (!member && !of_enumeration_operand(*f, operands.all)))
        return done;
    if (form.reversed && form.name == PreprocessingOpOrPunc::EqualEqual &&
        matched_by_not_equal(context, templates, d, operands.all.span()))
        return done;
    resolution.consider(Candidate{.function = *f,
                                  .rewritten = form.rewritten,
                                  .reversed = form.reversed,
                                  .introduction = introduction});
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
    /* [conv.array]: an array operand is its first element's address */
    if (auto array = operand.type().as_array())
        return context.pointer_to(array->element());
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
    Type x = context.unqualified(left.type());
    if (is_comparison(op) && right && !x.as_array() &&
        x == context.unqualified(right->type()))
        return {x, x};
    if (assigns(op) || op == PreprocessingOpOrPunc::PlusPlus ||
        op == PreprocessingOpOrPunc::MinusMinus ||
        op == PreprocessingOpOrPunc::Comma ||
        op == PreprocessingOpOrPunc::Count ||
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

/* [over.match.oper]/3.4: the operator whose functions are a comparison's
   rewritten candidates: operator<=> for a relational operator or <=>
   itself, operator== for an equality operator */
static Optional<PreprocessingOpOrPunc>
rewritten_operator(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
        return PreprocessingOpOrPunc::EqualEqual;
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::Spaceship:
        return PreprocessingOpOrPunc::Spaceship;
    default:
        return none_value;
    }
}

/* [over.match.oper]/3.2: the unqualified lookup of operator `name`, from
   where the template wrote it in an instantiation */
Analysed<LookupResult>
ExpressionRules::operator_lookup(Location at, Name name,
                                 CheckedSpan<const Expression> operands)
{
    if (!template_wrote)
        return operator_lookup(at, name, operands, context.scope(), none_value);
    auto found = operator_lookup(at, name, operands, template_wrote->scope,
                                 template_wrote->before);
    if (!found)
        return found.failure();
    /* ([temp.inst]/1: what a block of the template declares, the
       specialization's block declares for its arguments) */
    auto first = found->first_entry();
    if (!first || !first->is_block_declaration())
        return found;
    auto made =
        operator_lookup(at, name, operands, context.scope(), none_value);
    if (!made)
        return made.failure();
    if (auto here = made->first_entry(); here && here->is_block_declaration())
        return made;
    return found;
}

/* ... from scope `from`, of the functions declared before `before`, member
   functions ignored */
Analysed<LookupResult>
ExpressionRules::operator_lookup(Location at, Name name,
                                 CheckedSpan<const Expression> operands,
                                 Scope from, Optional<DeclarationIndex> before)
{
    if (name.operator_token() == PreprocessingOpOrPunc::Equal)
        return LookupResult();
    NameLookup lookup(context);
    lookup.of_operands(operands);
    lookup.ignore_members();
    if (before)
        lookup.before(*before);
    EnteredScope written_in(context, from);
    if (!context.watch())
        return lookup.unqualified(name, at);
    uint32_t written = UINT32_MAX;
    if (before)
        written = at.token_number();
    return ArgumentDependentLookup::found_for(
        context, lookup, none_value, name, at,
        searched_by_operator(context, operands), written);
}

/* [over.match.oper]/3.1: the member candidates, of the first operand's
   class */
Checked
ExpressionRules::consider_member_operators(OverloadResolution &resolution,
                                           OperatorForm form,
                                           const OperandOrder &operands)
{
    Expression object = operands.all[0];
    form.of = object.type().as_class();
    if (!form.of)
        return done;
    auto found = MemberLookupRules(context).lookup(
        *form.of, Name::operator_of(form.name), object.where());
    if (!found)
        return found.failure();
    TemplateRules templates(context);
    if (!form.rewritten)
        for (Declaration d : found->found)
            resolution.foresee(d);
    for (auto it = found->found.begin(); it != found->found.end(); ++it)
        if (Checked considered =
                consider_operator(resolution, templates, *it, form, operands,
                                  it.entry().using_introduction());
            !considered)
            return considered.failure();
    return done;
}

/* `operand` is of a class with conversion functions */
bool ExpressionRules::has_conversions(Expression operand)
{
    auto c = operand.type().as_class();
    if (!c)
        return false;
    /* ([expr.prim.lambda.closure]/8: a generic lambda's are a conversion
       function template's specializations, which visible() leaves out) */
    if (c->is_closure() && !c->closure()->has_lambda_capture() &&
        c->closure()->call_operator() &&
        c->closure()->call_operator()->as_template())
        return true;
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

/* [over.match.oper]/3: the candidates of the operator functions named
   `form.name`: the members of the first operand's class, and the non-member
   `functions`; for each a synthesized one of the operands reversed too when
   `reversed` (/3.4) */
Checked ExpressionRules::consider_operators(
    OverloadResolution &resolution, OperatorForm form, bool reversed,
    const ScratchFrame<Declaration> &functions, const OperandOrder &forwards,
    const OperandOrder &backwards)
{
    OperatorForm other = form;
    other.rewritten = true;
    other.reversed = true;
    if (!form.rewritten)
        for (Declaration d : functions)
            resolution.foresee(d);
    if (Checked considered =
            consider_member_operators(resolution, form, forwards);
        !considered)
        return considered.failure();
    if (reversed)
        if (Checked considered =
                consider_member_operators(resolution, other, backwards);
            !considered)
            return considered.failure();
    TemplateRules templates(context);
    for (Declaration d : functions) {
        if (Checked considered =
                consider_operator(resolution, templates, d, form, forwards);
            !considered)
            return considered.failure();
        if (!reversed)
            continue;
        if (Checked considered =
                consider_operator(resolution, templates, d, other, backwards);
            !considered)
            return considered.failure();
    }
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
   function").  The built-in candidates ([over.built]) take a class operand
   its conversion functions convert (BuiltInCandidates), and one of
   enumeration type (built_in_operands): the best of them competes.  None is
   the result when it is chosen, or there is no candidate at all, and the
   built-in operator's rules say why the operands are invalid */
Analysed<Optional<Expression>>
ExpressionRules::overloaded_operator(Location at, PreprocessingOpOrPunc op,
                                     Expression left,
                                     Optional<Expression> right)
{
    /* (co_await has no punctuator) */
    PreprocessingOpOrPunc primary = op;
    if (op != PreprocessingOpOrPunc::Count)
        primary = preprocessing_op_or_punc_primary(op);
    bool of_class =
        left.type().as_class() || (right && right->type().as_class());
    Name name = Name::operator_of(primary);
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(left);
    if (right)
        operands.append(*right);
    /* (the operands of a candidate's parameters after its object, and those
       of a reversed candidate, /3.4.2: before the resolution, whose
       candidates grow) */
    ScratchFrame<Expression> after_left(context.scratch);
    if (right)
        after_left.append(*right);
    ScratchFrame<Expression> reversed(context.scratch);
    if (right)
        reversed.append(*right);
    reversed.append(left);
    ScratchFrame<Expression> after_right(context.scratch);
    after_right.append(left);
    OperandOrder forwards{.all = operands, .after_object = after_left};
    OperandOrder backwards{.all = reversed, .after_object = after_right};
    /* [temp.inst]/2: the members and bases of an operand's class */
    for (Expression operand : operands)
        if (operand.type().as_class())
            if (Checked made = TemplateRules(context).complete(operand.type());
                !made)
                return made.failure();
    bool searched = primary != PreprocessingOpOrPunc::Equal;
    auto unqualified = operator_lookup(at, name, operands.span());
    if (!unqualified)
        return unqualified.failure();
    ArgumentDependentLookup dependent(context, name, *unqualified, operands,
                                      searched);
    dependent.for_operands(operands);
    /* (/3.4: the rewritten candidates' functions, of another name for all
       but == and <=>) */
    Optional<PreprocessingOpOrPunc> rewritten;
    if (right && context.has(LanguageFeature::ThreeWayComparisonOperator))
        rewritten = rewritten_operator(primary);
    bool of_another_name = rewritten && *rewritten != primary;
    Name rewritten_name = Name::operator_of(rewritten.value_or(primary));
    LookupResult rewritten_found;
    if (of_another_name) {
        auto found = operator_lookup(at, rewritten_name, operands.span());
        if (!found)
            return found.failure();
        rewritten_found = *found;
    }
    ArgumentDependentLookup rewritten_dependent(
        context, rewritten_name, rewritten_found, operands, of_another_name);
    rewritten_dependent.for_operands(operands);
    /* (found before the resolution, whose candidates grow) */
    ScratchFrame<Declaration> functions(context.scratch);
    for (Declaration d : *unqualified)
        functions.append(d);
    while (Optional<Declaration> d = dependent.next())
        functions.append(*d);
    ScratchFrame<Declaration> rewritten_functions(context.scratch);
    for (Declaration d : rewritten_found)
        rewritten_functions.append(d);
    while (Optional<Declaration> d = rewritten_dependent.next())
        rewritten_functions.append(*d);
    OverloadResolution resolution(context, at, name, operands);
    resolution.operands();
    if (Checked considered = consider_operators(
            resolution, {.name = primary, .of = {}},
            rewritten && !of_another_name, functions, forwards, backwards);
        !considered)
        return considered.failure();
    if (of_another_name)
        if (Checked considered = consider_operators(
                resolution, {.name = *rewritten, .rewritten = true, .of = {}},
                true, rewritten_functions, forwards, backwards);
            !considered)
            return considered.failure();
    if (!resolution.has_candidates())
        return Optional<Expression>();
    /* (12: "If the operator is the operator ,, the unary operator &, or
       the operator ->, and there are no viable functions, then the
       operator is assumed to be the built-in operator") */
    /* ([expr.await]/3: "If no viable functions are found, o is a.") */
    if (!of_class || primary == PreprocessingOpOrPunc::Comma ||
        primary == PreprocessingOpOrPunc::Count ||
        (primary == PreprocessingOpOrPunc::Ampersand && !right))
        resolution.built_in(built_in_operands(primary, left, right));
    else if (has_conversions(left) || (right && has_conversions(*right))) {
        auto built_in = BuiltInCandidates(context, primary, left, right).best();
        if (!built_in)
            return built_in.failure();
        resolution.built_in(built_in->types);
    }
    OverloadResolution::Attempt attempt(resolution);
    auto best = resolution.best_operator(attempt);
    if (!best)
        return best.failure();
    if (!*best)
        return Optional<Expression>();
    Candidate chosen = resolution.chosen();
    /* (the reversed candidate's operands in the order of its parameters) */
    if (chosen.reversed) {
        ConversionSequence first = attempt.sequences[0];
        attempt.sequences.set(0, attempt.sequences[1]);
        attempt.sequences.set(1, first);
        operands.set(0, *right);
        operands.set(1, left);
    }
    auto called = operator_call(at, chosen, operands, attempt.sequences);
    if (!called)
        return called.failure();
    if (!chosen.rewritten)
        return Optional<Expression>(*called);
    auto result = rewritten_comparison(at, primary, chosen, *called);
    if (!result)
        return result.failure();
    return Optional<Expression>(*result);
}

/* the call of the operator function `chosen` for `operands`, whose
   conversions are `sequences` */
Analysed<Expression> ExpressionRules::operator_call(
    Location at, const Candidate &chosen,
    const ScratchFrame<Expression> &operands,
    const ScratchFrame<ConversionSequence> &sequences)
{
    Function f = chosen.function;
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : f.parameters())
        parameters.append(parameter.type);
    /* (an operator function has no ellipsis, [over.oper]/8: nothing is
       reported at an argument as written) */
    ScratchFrame<SyntaxElement> written(context.scratch);
    /* (a member's arguments: the operands after the object) */
    ScratchFrame<Expression> rest(context.scratch);
    if (operands.size() == 2)
        rest.append(operands[1]);
    ScratchFrame<Expression> converted(context.scratch);
    Optional<Expression> call;
    /* [over.match.oper]/2: "the operands are sequenced in the order
       prescribed for the built-in operator" */
    bool assigns = operands.size() == 2 &&
                   is_assignment_operator(f.name().operator_token());
    /* [over.binary]/1: "If a member function is selected, the expression
       is interpreted as x . operator @ ( y )": the first operand is the
       object, the rest its arguments */
    if (f.member_of())
        if (Checked checked = AccessRules(context).accessible(
                at, f, *operands[0].type().as_class(), chosen.introduction);
            !checked)
            return checked.failure();
    if (f.member_of() && !f.has_explicit_object()) {
        context.operators_chosen++;
        auto passed = pass_arguments(SyntaxElement(), at, parameters, rest,
                                     written, sequences, 1, &converted);
        if (!passed)
            return passed.failure();
        Expression object = operands[0];
        /* [class.temporary]/2: a class prvalue's member is called on its
           materialized temporary */
        if (object.category() == ValueCategory::Prvalue)
            object = new (context) Materialize(object);
        object = to_member_class(object, f);
        if (Checked checked =
                EnableIfRules(context).diagnose(at, f, converted, object);
            !checked)
            return checked.failure();
        Expression pointer = new (context) AddressOf(object.where(), object);
        call = Expression(new (context) MemberCall(at, f, pointer, converted,
                                                   false, assigns));
    } else {
        /* "Otherwise, if a non-member function is selected, the expression
           is interpreted as operator @ ( x , y )" */
        context.operators_chosen++;
        auto passed = pass_arguments(SyntaxElement(), at, parameters, operands,
                                     written, sequences, 0, &converted, f);
        if (!passed)
            return passed.failure();
        call =
            Expression(new (context) CallExpression(at, f, converted, assigns));
    }
    context.mark_operator_syntax(*call, chosen.rewritten || chosen.reversed);
    call = call_made(context, *call);
    /* [expr.const]/13: an overloaded operator's call may be immediate */
    if (f.constexpr_kind() != ConstexprKind::Consteval)
        return *call;
    return ConstantExpressionRules(context).immediate(at, *call, f);
}

/* [over.match.oper]/8: "If a rewritten operator<=> candidate is selected
   by overload resolution for an operator @, x @ y is interpreted as
   0 @ (y <=> x) if the selected candidate is a synthesized candidate with
   reversed order of parameters, or (x <=> y) @ 0 otherwise, using the
   selected rewritten operator<=> candidate"; /9: "If a rewritten
   operator== candidate is selected by overload resolution for an
   operator @, its return type shall be cv bool, and x @ y is interpreted
   as" its negation for != (`called`: the candidate's call) */
Analysed<Expression>
ExpressionRules::rewritten_comparison(Location at, PreprocessingOpOrPunc op,
                                      Candidate chosen, Expression called)
{
    if (*rewritten_operator(op) == PreprocessingOpOrPunc::EqualEqual) {
        Type returned = called.type().unqualified();
        bool boolean = returned == Type::fundamental(FundamentalType::Bool);
        bool extension =
            returned.is_integral() || returned.is_unscoped_enumeration();
        /* [impl.clang]: an integral or unscoped enumeration type with a
           warning, but in a substitution ([temp.deduct]/8) a failure */
        if (!boolean && extension && !context.is_trapping()) {
            context.extension_warning(
                at, "rewrite-not-bool",
                "ISO C++20 requires return type of selected "
                "'operator==' function for rewritten '{}' "
                "comparison to be 'bool', not '{}'",
                preprocessing_op_or_punc_spelling(op), called.type());
            context.note(chosen.function.where(), "declared here");
        } else if (!boolean) {
            Failed failed = context.ill_formed(
                at, "over.match.oper",
                "return type '{}' of selected 'operator==' function for "
                "rewritten '{}' comparison is not 'bool'",
                called.type(), preprocessing_op_or_punc_spelling(op));
            context.note(chosen.function.where(), "declared here");
            return failed;
        }
        if (op == PreprocessingOpOrPunc::EqualEqual)
            return called;
        return unary_values(at, UnaryOperator::Not, called);
    }
    Expression zero = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Int), 0,
                          LiteralCategory::Integer);
    Optional<BinaryOperator> comparison = binary_operator_of(op);
    Expression left = called;
    Expression right = zero;
    if (chosen.reversed)
        std::swap(left, right);
    auto compared = binary_values(at, *comparison, left, right);
    if (!compared)
        context.note(chosen.function.where(),
                     "while rewriting comparison as call to 'operator<=>' "
                     "declared here");
    return compared;
}

} // namespace cplusplus::sema2
