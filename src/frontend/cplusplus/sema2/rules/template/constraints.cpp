/*
 * constraints.cpp: [temp.concept] concepts, [temp.constr] constraints and
 * their satisfaction, ported from the old analysis's rules
 * (sema/template/constraints.cpp) onto sema2's model.
 *
 *     concept-definition:
 *         concept concept-name = constraint-expression ;
 *
 * [temp.concept]/1: "A concept is a template that defines constraints on
 * its template arguments."  Here a concept is a template whose pattern is a bool variable, its
 * initializer the constraint-expression analysed as far as it depends on
 * no parameter.  A concept-id with dependent arguments is a dependent
 * template-id (VariableTemplateId); with none, its satisfaction, a bool
 * prvalue ([temp.names]/8).  Satisfaction ([temp.constr.constr]) follows
 * the expression: && and || are conjunctions and disjunctions, evaluated
 * left to right with the right one skipped when the left decides
 * ([temp.constr.op]/3, /4); any other expression is an atomic constraint,
 * substituted, where a substitution failure is "not satisfied"
 * ([temp.constr.atomic]/3), then evaluated.
 */

#include "port/stack-guard.h"
#include "../class/access.h"
#include "templates.h"
#include "constraint-order.h"
#include "../class/access.h"
#include "../overload/overloaded-address.h"
#include "../expression/decltype-operand.h"
#include "../expression/decltype-type.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../../context/expression-printer.h"
#include "../../context/expression-nodes.h"
#include "../../syntax/syntax.h"
#include "../../context/specializations.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"

namespace cplusplus::sema2
{

Optional<Connective> connective(Expression e)
{
    if (e.kind() == ExpressionKind::Logical)
        return Connective{
            .and_ = e.is_logical_and(), .left = e.left(), .right = e.right()};
    if (e.kind() == ExpressionKind::Dependent &&
        e.dependent_form() == DependentForm::Logical)
        return Connective{.and_ = e.dependent_operator() != 0,
                          .left = e.operand(0),
                          .right = e.operand(1)};
    return {};
}

/* [temp.constr.atomic]/3: "E shall be a constant expression of type
   bool": of each atomic constraint whose type no argument decides, checked
   at the concept's definition (as clang does) */
Checked atomic_constraints_bool(Context &context, Expression e)
{
    if (auto parts = connective(e)) {
        if (Checked checked = atomic_constraints_bool(context, parts->left);
            !checked)
            return checked;
        return atomic_constraints_bool(context, parts->right);
    }
    /* ([impl.clang]: a dependent variable template-id's type is the
       specialization's) */
    if (e.is_type_dependent() || e.kind() == ExpressionKind::VariableTemplateId)
        return done;
    Type type = e.type().unqualified();
    if (type == Type::fundamental(FundamentalType::Bool))
        return done;
    return context.ill_formed(e.where(), "temp.constr.atomic",
                              "atomic constraint must be of type 'bool' "
                              "(found '{}')",
                              type);
}

/* [temp.names]/8: "A concept-id evaluates to true if the concept's
   normalized constraint-expression ([temp.constr.decl]) is satisfied
   ([temp.constr.constr]) by the specified template arguments and false
   otherwise." */
Analysed<Satisfaction>
TemplateRules::concept_satisfied(Template concept_,
                                 CheckedSpan<const TemplateArgument> arguments,
                                 Location at)
{
    Optional<Declaration> pattern = concept_.pattern();
    /* (an invalid concept's: its error reported at its definition) */
    if (!pattern || !pattern->as_variable() ||
        !pattern->as_variable()->initializer())
        return Failed{Failure::Diagnosed};
    /* (the substitution copies `arguments` before it evaluates anything,
       so a scratch frame's span is read while it is valid) */
    uint32_t errors = context.errors();
    bool dependent = false;
    for (TemplateArgument argument : arguments)
        dependent = dependent || context.is_dependent(argument);
    Optional<Scope> region;
    if (!dependent)
        region = concept_.scope().outside_template_parameters();
    ConceptScope asked(context, region);
    auto result = constraint_satisfied(*pattern->as_variable()->initializer(),
                                       concept_, arguments, at);
    if (!result && context.errors() != errors)
        context.note(at,
                     "while checking the satisfaction of concept '{}' "
                     "requested here",
                     Declaration(concept_));
    return result;
}

Analysed<bool> TemplateRules::satisfies(Function f, Location at)
{
    if (auto known = f.satisfied();
        known && *known != Satisfaction::UnsatisfiedByAssignment) {
        if (context.watch())
            (*context.watch()).uses_answer(KeptAnswer::satisfaction(f));
        return holds(*known);
    }
    Optional<Expression> constraint = f.trailing_requires_clause();
    if (!constraint)
        return true;
    Function declared = f.original_constructor();
    Optional<Class> made = declared.friend_of_instance();
    if (Optional<Declaration> owner = declared.scope().owner(); owner && !made)
        made = owner->as_class();
    Substitution substitution(context, at);
    if (!made || !enclose(*made, substitution))
        return true;
    if (context.constraint_depth > context.template_depth() ||
        port::stack_guard_low())
        return context.not_yet(at, "temp.constr.atomic",
                               "constraints nested this deeply");
    Deeper deeper(context.constraint_depth);
    KeptAnswer answer(context);
    /* [class.access]/1: a member's requires-clause names what the class's
       members may, wherever its satisfaction is asked; [expr.prim.this]/2:
       `*this` in it has the function's cv-qualifiers */
    Optional<Type> object;
    if (declared.is_called_on_object() && !declared.friend_of_instance())
        object = Type::of_class(*made).qualified(declared.object_qualifiers());
    DeclaratorScope member(context, made->members(), object);
    uint32_t errors = context.errors();
    uint32_t diagnosed = context.constraint_failures.on_diagnosed;
    Diagnostics::Question satisfaction(context);
    auto result = satisfaction.settled(substitution.satisfied(*constraint));
    if (!result && context.errors() != errors)
        context.note(at,
                     "while checking constraint satisfaction for function "
                     "'{}' required here",
                     f.name());
    if (!result)
        return result.failure();
    if (context.constraint_failures.on_diagnosed == diagnosed) {
        f.set_satisfied(context, *result);
        answer.is_satisfaction(Declaration(f));
    }
    return holds(*result);
}

Analysed<bool> TemplateRules::eligible_member(Substitution &substitution,
                                              Function pattern)
{
    if (!pattern.is_constructor() && !pattern.name().is_destructor() &&
        !(pattern.name() == Name::operator_of(PreprocessingOpOrPunc::Equal)))
        return true;
    if (auto own = pattern.trailing_requires_clause()) {
        auto satisfied = substitution.satisfied(*own);
        if (!satisfied)
            return satisfied.failure();
        if (!holds(*satisfied))
            return false;
    }
    for (Declaration d : context.declared_in(pattern.scope(), pattern.name())) {
        Optional<Function> other = d.as_function();
        if (!other || *other == pattern || !other->trailing_requires_clause() ||
            !(other->parameters() == pattern.parameters()) ||
            !ConstraintOrder(context).more_constrained(*other, pattern))
            continue;
        auto satisfied =
            substitution.satisfied(*other->trailing_requires_clause());
        if (!satisfied)
            return satisfied.failure();
        if (holds(*satisfied))
            return false;
    }
    return true;
}

/* where the expression begins */
static Location leftmost(Expression e)
{
    while (e.operand_count() &&
           SourceReader::precedes(e.operand(0).where(), e.where()))
        e = e.operand(0);
    return e.where();
}

static bool names_diagnosed(Expression e)
{
    if (e.kind() != ExpressionKind::Name || !e.declaration())
        return false;
    auto v = e.declaration()->as_variable();
    return v && v->is_constexpr() && !v->initializer();
}

static bool is_named(const Context &context, Name name, std::string_view text)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    return std::string_view(spelled, length) == text;
}

bool declared_in_std(Declaration d)
{
    for (Optional<Scope> s = d.scope(); s; s = s->enclosing())
        if (auto owner = s->owner())
            if (auto space = owner->as_namespace(); space && space->is_std())
                return true;
    return false;
}

/* the template `t` is std::is_assignable, or libstdc++'s class behind that
   alias template */
static bool is_std_assignable(const Context &context, Template t)
{
    return (is_named(context, t.name(), "is_assignable") ||
            is_named(context, t.name(), "__details_is_assignable")) &&
           declared_in_std(t);
}

/* the type arguments of `of`, added to `types` */
static void type_arguments(const Context &context, Specialization of,
                           ScratchFrame<Type> *types)
{
    for (TemplateArgument argument : of.arguments())
        if (argument.kind == TemplateArgumentKind::Type)
            types->append(context.bound_type(argument.type));
}

/* [impl.clang]: whether clang explains the false atomic constraint,
   written `pattern` and substituted `e`, by performing an assignment:
   __is_assignable itself, std::is_assignable_v<T, U>,
   std::is_assignable<T, U>::value or a concept-id false by one.  Its own
   expression tells, nothing else of the unit.  `types`: the assignment's,
   where they are its own */
static bool false_by_assignment(Context &context, Expression pattern,
                                Expression e, ScratchFrame<Type> *types)
{
    while (e.kind() == ExpressionKind::Conversion ||
           e.kind() == ExpressionKind::LvalueToRvalue)
        e = e.operand();
    if (e.kind() == ExpressionKind::TypeTrait) {
        if (e.trait() != TypeTraitKind::IsAssignable)
            return false;
        for (Type type : e.trait_arguments())
            types->append(type);
        return true;
    }
    if (e.kind() == ExpressionKind::Name && e.declaration())
        if (auto variable = e.declaration()->as_variable()) {
            auto owner = variable->scope().owner();
            if (auto made = variable->specialization())
                type_arguments(context, *made, types);
            else if (owner && owner->as_class())
                if (auto within = owner->as_class()->specialization())
                    type_arguments(context, *within, types);
        }
    if (context.is_false_by_assignment(e))
        return true;
    while (pattern.kind() == ExpressionKind::Conversion ||
           pattern.kind() == ExpressionKind::LvalueToRvalue)
        pattern = pattern.operand();
    if (pattern.kind() == ExpressionKind::VariableTemplateId) {
        Template t = context.specialization(pattern.written_variable()).of();
        return is_named(context, t.name(), "is_assignable_v") &&
               declared_in_std(t);
    }
    if (pattern.kind() == ExpressionKind::DependentScopeName) {
        auto qualifier =
            pattern.scoped_qualifier().as_dependent_specialization();
        return qualifier &&
               is_named(context, pattern.unresolved_name(), "value") &&
               is_std_assignable(context,
                                 context.specialization(*qualifier).of());
    }
    if (e.kind() != ExpressionKind::Name || !e.declaration())
        return false;
    auto variable = e.declaration()->as_variable();
    if (!variable || !is_named(context, variable->name(), "value"))
        return false;
    auto owner = variable->scope().owner();
    if (!owner || !owner->as_class())
        return false;
    auto made = owner->as_class()->specialization();
    return made && is_std_assignable(context, made->of());
}

void TemplateRules::explain_assignments(uint32_t start)
{
    for (uint32_t i = start; i < context.constraint_failures.assignments.size();
         i++) {
        Context::ConstraintFailures::Assignment failed =
            context.constraint_failures.assignments[i];
        bool again = false;
        for (uint32_t j = start; j < i; j++)
            again =
                again ||
                (context.constraint_failures.assignments[j].at == failed.at &&
                 context.constraint_failures.assignments[j].to == failed.to &&
                 context.constraint_failures.assignments[j].from ==
                     failed.from);
        if (!again)
            ExpressionRules(context).explain_assignment(failed.at, failed.to,
                                                        failed.from);
    }
    context.constraint_failures.assignments.truncate(start);
}

bool TemplateRules::explained_by_assignment(Expression failed)
{
    InitializationRules initialization(context);
    for (;;) {
        while (failed.kind() == ExpressionKind::Conversion)
            failed = failed.operand();
        auto parts = connective(failed);
        if (!parts || !parts->and_)
            return context.is_false_by_assignment(failed);
        auto left = initialization.constant_value(parts->left);
        if (!left || !*left)
            return false;
        if (**left == ConstantValue{})
            failed = parts->left;
        else
            failed = parts->right;
    }
}

/* (one the arguments make invalid stays as written) */
static void substitute_quietly(Context &context, Substitution &substitution,
                               Optional<Expression> &constraint)
{
    if (!constraint)
        return;
    Diagnostics::Trap trap(context);
    if (auto made = substitution.expression(*constraint))
        constraint = *made;
}

/* [temp.over.link]/6: the constraints of a member template of a class
   template's specialization, that class's arguments in them */
TemplateConstraints TemplateRules::enclosed_constraints(Template of)
{
    TemplateConstraints found = origin(of).constraints();
    if (origin(of) == of)
        return found;
    Substitution substitution(context, of.where(), of.depth(),
                              CheckedSpan<const TemplateArgument>());
    if (!enclose(of, substitution))
        return found;
    substitution.keep_concepts = true;
    substitute_quietly(context, substitution, found.joined);
    substitute_quietly(context, substitution, found.requires_clause);
    substitute_quietly(context, substitution, found.trailing);
    return found;
}

/* [temp.constr.atomic]/3: whether the check of `constraint` for `of` and
   these arguments is under way, and asks for itself.  [impl.clang]: seen
   at an atomic constraint, not at the concept-id that names it */
static bool depends_on_itself(Context &context, Expression constraint,
                              Template of,
                              CheckedSpan<const TemplateArgument> arguments)
{
    if (constraint.kind() == ExpressionKind::VariableTemplateId)
        return false;
    bool found = false;
    for (const Context::ActiveConstraint &active : context.active_constraints) {
        if (!(Declaration(active.of) == Declaration(of)) ||
            active.arguments.size() != arguments.size())
            continue;
        bool same = true;
        for (size_t i = 0; i < arguments.size(); i++)
            same = same && active.arguments[i] == arguments[i];
        found = found || same;
    }
    return found;
}

/* [temp.constr.constr]: whether `constraint`, of the template `of`, is
   satisfied by `arguments` */
Analysed<Satisfaction> TemplateRules::constraint_satisfied(
    Expression constraint, Template of,
    CheckedSpan<const TemplateArgument> arguments, Location at,
    Optional<Template> within)
{
    Specializations published(context);
    /* (the same arguments answer each enclosing specialization's: not
       remembered) */
    bool member = within && within->scope() != of.scope();
    /* (one false by an assignment is explained by its check, made again) */
    if (auto known = published.satisfied(of, arguments);
        known && !member && *known != Satisfaction::UnsatisfiedByAssignment)
        return *known;
    OwnedArray<TemplateArgument> asked;
    for (TemplateArgument argument : arguments)
        asked.append(argument);
    /* (a constraint whose check asks for itself ends here; clang's
       -ftemplate-depth) */
    if (context.constraint_depth > context.template_depth() ||
        port::stack_guard_low())
        return context.not_yet(at, "temp.constr.atomic",
                               "constraints nested this deeply");
    if (depends_on_itself(context, constraint, of, arguments)) {
        /* (no substitution failure) */
        Diagnostics::Reported reported(context);
        DiagnosticText written;
        ExpressionPrinter(context, written).print_written(constraint, 99);
        (void)context.ill_formed(constraint.where(), "temp.constr.atomic",
                                 "satisfaction of constraint '{}' depends on "
                                 "itself",
                                 written.text());
        /* (asked once more by the same check, the answer is known) */
        (void)published.satisfied(of, {asked.data(), asked.size()},
                                  Satisfaction::Unsatisfied);
        return Satisfaction::Unsatisfied;
    }
    Deeper deeper(context.constraint_depth);
    KeptAnswer answer(context);
    context.active_constraints.append(
        {.of = of, .arguments = {asked.data(), asked.size()}});
    Substitution substitution(context, at, of.depth(), arguments);
    Template enclosed = of;
    if (member)
        enclosed = *within;
    (void)enclose(enclosed, substitution);
    uint32_t diagnosed = context.constraint_failures.on_diagnosed;
    Diagnostics::Question satisfaction(context);
    auto result = satisfaction.settled(substitution.satisfied(constraint));
    context.active_constraints.truncate(context.active_constraints.size() - 1);
    /* (nor an answer an error before gave) */
    if (result && !member &&
        context.constraint_failures.on_diagnosed == diagnosed)
        answer.is_satisfaction(
            published.satisfied(of, {asked.data(), asked.size()}, *result));
    return result;
}

/* [temp.constr.normal]/1.4: "The normal form of a concept-id C<A1, ..., An>
   is the normal form of the constraint-expression of C, after substituting
   A1, ..., An for C's respective template parameters in the parameter
   mappings in each atomic constraint": so an argument that does not
   substitute leaves the atomic constraints that use its parameter not
   satisfied, not the concept-id ([impl.clang]) */
Analysed<Optional<Satisfaction>>
Substitution::partly_invalid_concept(Expression constraint)
{
    Specialization written =
        context.specialization(constraint.written_variable());
    Template concept_ = written.of();
    Optional<Declaration> pattern = concept_.pattern();
    if (!pattern || !pattern->as_variable() ||
        !pattern->as_variable()->initializer() ||
        written.argument_count() != concept_.parameter_count() ||
        written.argument_count() > 64)
        return Optional<Satisfaction>();
    ScratchFrame<TemplateArgument> made(context.scratch);
    uint64_t invalid_here = 0;
    for (uint32_t i = 0; i < written.argument_count(); i++) {
        TemplateArgument given = written.argument(i);
        if (given.kind == TemplateArgumentKind::Pack ||
            concept_.parameter(i).pack)
            return Optional<Satisfaction>();
        used_invalid = false;
        Diagnostics::Trap trap(context);
        auto argument = substituted_argument(given, ArgumentMatching::Matched);
        if (argument && *argument && !used_invalid) {
            made.append(**argument);
            continue;
        }
        if (!argument &&
            (argument.failure().why != Failure::Diagnosed || !trap.sprung()))
            return argument.failure();
        if (!argument)
            trap.answered();
        invalid_here |= uint64_t{1} << i;
        made.append(TemplateArgument::of_type(
            Type::fundamental(FundamentalType::Void)));
    }
    if (!invalid_here)
        return Optional<Satisfaction>();
    Substitution inner(context, constraint.where(), concept_.depth(),
                       made.span());
    inner.invalid_at = invalid_here;
    (void)TemplateRules(context).enclose(concept_, inner);
    auto satisfied = inner.satisfied(*pattern->as_variable()->initializer());
    if (!satisfied)
        return satisfied.failure();
    return Optional<Satisfaction>(*satisfied);
}

Analysed<Satisfaction> Substitution::satisfied(Expression constraint)
{
    /* (access is part of the answer, also where a base-specifier's names are
       checked later) */
    ImmediateAccess immediate(context);
    if (auto parts = connective(constraint)) {
        /* [temp.constr.op]/2: "To determine if a conjunction is
           satisfied, the satisfaction of the first operand is checked.
           If that is not satisfied, the conjunction is not satisfied.";
           /3: "If that is satisfied, the disjunction is satisfied." */
        uint32_t explained = context.constraint_failures.assignments.size();
        auto first = satisfied(parts->left);
        if (!first)
            return first;
        if (holds(*first) != parts->and_)
            return *first;
        auto second = satisfied(parts->right);
        if (second && holds(*second))
            context.constraint_failures.assignments.truncate(explained);
        /* (a disjunction that is not is so by both) */
        if (second && !parts->and_ && !holds(*second) &&
            *first == Satisfaction::UnsatisfiedByAssignment)
            return *first;
        return second;
    }
    /* [temp.constr.atomic]/3: "To determine if an atomic constraint is
       satisfied, the parameter mapping and template arguments are first
       substituted into its expression.  If substitution results in an
       invalid type or expression, the constraint is not satisfied." */
    if (constraint.kind() == ExpressionKind::VariableTemplateId &&
        context.specialization(constraint.written_variable())
            .of()
            .is_concept()) {
        auto partly = partly_invalid_concept(constraint);
        if (!partly)
            return partly.failure();
        if (*partly)
            return **partly;
    }
    used_invalid = false;
    auto substituted = trapped(constraint);
    if (!substituted)
        return substituted.failure();
    if (!*substituted || used_invalid)
        return Satisfaction::Unsatisfied;
    if (may_wait && (**substituted).is_value_dependent()) {
        requirement_waits = true;
        return Satisfaction::Satisfied;
    }
    /* "Otherwise, the lvalue-to-rvalue conversion ([conv.lval]) is
       performed if necessary, and E shall be a constant expression of
       type bool." */
    InitializationRules initialization(context);
    auto value = initialization.pointer_value(**substituted);
    if (!value)
        return value.failure();
    /* (an error here is no substitution failure, [temp.deduct]/8) */
    Diagnostics::Reported reported(context);
    Type type = value->type().unqualified();
    if (!(type == Type::fundamental(FundamentalType::Bool)))
        return context.ill_formed(constraint.where(), "temp.constr.atomic",
                                  "atomic constraint must be of type 'bool' "
                                  "(found '{}')",
                                  type);
    uint32_t errors = context.errors();
    auto constant = initialization.constant_value(*value);
    if (!constant)
        return constant.failure();
    /* (one that names a variable whose initializer is ill-formed: that is
       the error, or was) */
    if (!*constant && names_diagnosed(**substituted)) {
        if (context.errors() != errors)
            return Failed{Failure::Diagnosed};
        context.constraint_failures.on_diagnosed++;
        return Satisfaction::Unsatisfied;
    }
    if (!*constant) {
        Failed failed = context.ill_formed(
            leftmost(constraint), "temp.constr.atomic",
            "substitution into constraint expression resulted in a "
            "non-constant expression");
        initialization.explain_not_constant(*value, type);
        /* ([impl.clang]: the requires-expression around a nested-requirement
           is false all the same) */
        if (in_nested_requirement)
            return Satisfaction::Unsatisfied;
        return failed;
    }
    if (!(**constant == ConstantValue{}))
        return Satisfaction::Satisfied;
    ScratchFrame<Type> types(context.scratch);
    if (false_by_assignment(context, constraint, **substituted, &types)) {
        /* (its value is inherited: the arguments of the class named) */
        Expression named = constraint;
        while (named.kind() == ExpressionKind::Conversion ||
               named.kind() == ExpressionKind::LvalueToRvalue)
            named = named.operand();
        if (types.size() != 2 &&
            named.kind() == ExpressionKind::DependentScopeName) {
            types.truncate(0);
            auto qualifier = this->type(named.scoped_qualifier());
            if (qualifier && *qualifier)
                if (auto c = (*qualifier)->as_class())
                    if (auto made = c->specialization())
                        type_arguments(context, *made, &types);
        }
        if (types.size() == 2)
            context.constraint_failures.assignments.append(
                {.at = constraint.where(), .to = types[0], .from = types[1]});
        return Satisfaction::UnsatisfiedByAssignment;
    }
    return Satisfaction::Unsatisfied;
}

Analysed<Optional<Expression>>
Substitution::trapped(Expression pattern,
                      Optional<DecltypeOperand &> operand_of)
{
    Diagnostics::Trap trap(context);
    auto made = expression(pattern);
    if (made)
        made = OverloadedAddress(context).settled(*made);
    if (made && operand_of)
        if (Checked checked = operand_of->finish(*made); !checked)
            made = checked.failure();
    if (!made && made.failure().why == Failure::Diagnosed && trap.sprung()) {
        /* (a requirement not met is no error of what asks) */
        trap.answered();
        return Optional<Expression>();
    }
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [expr.prim.req]/6: "The substitution of template arguments
   into a requires-expression may result in the formation of invalid
   types or expressions in its requirements or the violation of the
   semantic constraints of those requirements.  In such cases, the
   requires-expression evaluates to false; it does not cause the program
   to be ill-formed." */
Analysed<Satisfaction> Substitution::requirements(Expression pattern)
{
    return requirements(pattern, none_value);
}

/* ... its value, or, while a parameter or a requirement is still dependent
   (an alias template's or a default argument's, named in another template),
   a requires-expression of the substituted ones: what it asks is known when
   those arguments are.  (Checked first and rebuilt only then, as nearly all
   are decided; one inside another that is rebuilt is made once) */
Analysed<Expression> Substitution::requires_expression(Expression pattern)
{
    Location at = pattern.where();
    Restore<bool> outer(requirement_waits, false);
    if (!rebuilds_requires) {
        auto held = requirements(pattern, none_value);
        if (!held)
            return held.failure();
        if (!holds(*held) || !requirement_waits)
            return context.satisfaction_value(at, *held);
    }
    Restore<bool> rebuilds(rebuilds_requires, true);
    RebuiltRequires made;
    auto held = requirements(pattern, made);
    if (!held)
        return held.failure();
    if (!holds(*held) || !requirement_waits)
        return context.satisfaction_value(at, *held);
    FunctionParameters parameters = context.parameters_start();
    for (Parameter parameter : made.parameters)
        context.add_parameter(parameters, parameter);
    return new (context) RequiresNode(
        at, {made.requirements.data(), made.requirements.size()}, parameters,
        *made.scope, pattern.requirement_in_signature());
}

/* the parameter `name` declared in `written` after `last`: a pack known in
   part has made several of one name */
static Optional<Declaration> next_local(Scope written, Name name,
                                        Optional<Declaration> last)
{
    bool past = !last;
    for (Declaration d : written) {
        if (past && d.name() == name)
            return d;
        past = past || d == *last;
    }
    return none_value;
}

Analysed<Satisfaction>
Substitution::requirements(Expression pattern,
                           Optional<RebuiltRequires &> rebuilt)
{
    /* [expr.prim.req]/4: its parameters, of the substituted types */
    BlockScope block(context);
    if (rebuilt)
        rebuilt->scope = context.scope();
    Scope written = pattern.requirement_scope();
    Optional<Declaration> last_local;
    for (Parameter parameter :
         context.parameter_list(pattern.requirement_parameters())) {
        /* (named or not: each parameter's type is valid, /6; of a pack,
           one for each element) */
        ScratchFrame<Type> types(context.scratch);
        Diagnostics::Trapped why(context);
        auto valid = expand_parameter(parameter.type, types);
        if (!valid)
            return valid.failure();
        if (!*valid) {
            /* ([dcl.fct]/4: "a parameter shall not have type cv void") */
            if (explains_requirements && !parameter.type.as_pack_expansion())
                if (auto given = type(parameter.type);
                    given && *given && (*given)->is_void())
                    context.invalidity = {.cause =
                                              Invalidity::Cause::VoidParameter};
            if (explains_requirements && pattern.operand_count())
                explain_requirement(pattern.operand(0), why);
            return Satisfaction::Unsatisfied;
        }
        for (Type type : types) {
            if (type.is_dependent())
                requirement_waits = true;
            if (rebuilt) {
                Parameter one = parameter;
                one.type = type;
                rebuilt->parameters.append(one);
            }
        }
        Optional<Declaration> local;
        if (parameter.name)
            local = next_local(written, *parameter.name, last_local);
        if (local)
            last_local = local;
        /* (one left an expansion is a pack still) */
        bool pack = parameter.type.as_pack_expansion().has_value() &&
                    !(types.size() == 1 && types[0].as_pack_expansion());
        if (pack && local)
            rename_pack(*local);
        if (!parameter.name)
            continue;
        for (Type type : types) {
            Variable made = context.declare_variable(
                parameter.where, *parameter.name, type,
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true,
                 .inline_ = false});
            if (!local)
                continue;
            if (pack)
                pack_element(made);
            else
                rename(*local, made);
        }
    }
    /* "The substitution and semantic constraint checking proceeds in
       lexical order and stops when a condition that determines the result
       of the requires-expression is encountered." */
    for (Expression requirement_ : pattern.operands()) {
        auto held = requirement(requirement_, rebuilt);
        if (!held || !holds(*held))
            return held;
    }
    return Satisfaction::Satisfied;
}

/* the arguments of a return-type-requirement's `constraint` that name its
   first, decltype((E)), as the concept's defaults may (Unsatisfied: one is
   invalid with it) */
Analysed<Satisfaction>
Substitution::constrained_defaults(Expression constraint,
                                   ScratchFrame<TemplateArgument> &made)
{
    Specialization written =
        context.specialization(constraint.written_variable());
    auto invented =
        context.bound_type(written.argument(0).type).as_template_parameter();
    if (!invented)
        return Satisfaction::Satisfied;
    std::array<const TemplateArgument, 1> first{made[0]};
    for (uint32_t i = 1; i < made.size(); i++) {
        if (!context.is_dependent(made[i]))
            continue;
        Diagnostics::Trap trap(context);
        Substitution named(context, point, invented->depth,
                           {first.data(), first.size()});
        auto argument =
            named.substituted_argument(made[i], ArgumentMatching::Matched);
        if (!argument && argument.failure().why != Failure::Diagnosed)
            return argument.failure();
        if (!argument || !*argument)
            return Satisfaction::Unsatisfied;
        made.set(i, **argument);
    }
    return Satisfaction::Satisfied;
}

Analysed<Satisfaction>
Substitution::type_requirement(Expression pattern,
                               Optional<RebuiltRequires &> rebuilt)
{
    ScratchFrame<Type> types(context.scratch);
    Diagnostics::Trapped why(context);
    bool invalid = false;
    {
        Diagnostics::Trap trap(context);
        auto valid = expand_parameter(pattern.requirement_type(), types, false);
        if (!valid && valid.failure().why == Failure::Diagnosed &&
            trap.sprung()) {
            trap.answered();
            invalid = true;
        } else if (!valid)
            return valid.failure();
        else
            invalid = !*valid;
    }
    if (invalid) {
        explain_requirement(pattern, why);
        return Satisfaction::Unsatisfied;
    }
    for (Type type : types) {
        if (type.is_dependent())
            requirement_waits = true;
        if (!rebuilt)
            continue;
        if (pattern.requirement_implied())
            rebuilt->requirements.append(new (context) RequirementNode(
                pattern.where(), RequirementNode::Implied{type}));
        else
            rebuilt->requirements.append(
                new (context) RequirementNode(pattern.where(), type));
    }
    return Satisfaction::Satisfied;
}

Analysed<Satisfaction>
Substitution::nested_requirement(Expression pattern,
                                 Optional<RebuiltRequires &> rebuilt)
{
    Expression constraint = pattern.requirement_expression();
    Restore<bool> waiting(may_wait, true);
    Restore<bool> nested(in_nested_requirement, true);
    auto held = satisfied(constraint);
    /* (an erroneous one's error was its explanation) */
    if (explains_requirements && held && !holds(*held) &&
        !(constraint.where() == pattern.where()))
        explain(constraint, "because");
    if (!held || !holds(*held) || !rebuilt)
        return held;
    auto made = trapped(constraint);
    if (!made)
        return made.failure();
    /* (an operand of || these arguments make invalid) */
    if (!*made)
        return context.not_yet(pattern.where(), "expr.prim.req.nested",
                               "a dependent constraint one operand of which "
                               "is invalid");
    rebuilt->requirements.append(new (context) RequirementNode(
        pattern.where(), RequirementKind::Nested, **made));
    return held;
}

/* a return-type-requirement's `constraint` for a requires-expression rebuilt
   here: the parameter invented for decltype((E)) of a depth that none of the
   templates around has */
Expression Substitution::renumbered_constraint(Expression constraint)
{
    Specialization written =
        context.specialization(constraint.written_variable());
    auto invented =
        context.bound_type(written.argument(0).type).as_template_parameter();
    uint16_t levels = context.scope().template_levels();
    if (!invented || invented->depth >= levels)
        return constraint;
    std::array<const TemplateArgument, 1> first{TemplateArgument::of_type(
        context.template_parameter_type({.depth = levels}))};
    Substitution renamed(context, point, invented->depth,
                         {first.data(), first.size()});
    ScratchFrame<TemplateArgument> made(context.scratch);
    made.append(first[0]);
    for (uint32_t i = 1; i < written.argument_count(); i++) {
        auto argument = renamed.substituted_argument(written.argument(i),
                                                     ArgumentMatching::Matched);
        if (!argument || !*argument)
            return constraint;
        made.append(**argument);
    }
    return context.copy_written_values(
        new (context) VariableTemplateIdNode(
            constraint.where(), constraint.type(),
            Specializations(context).written(
                written.of(), made.span(),
                static_cast<uint16_t>(written.argument_count() -
                                      written.written_argument_count())),
            constraint.category(), constraint.written_qualifier()),
        constraint);
}

Analysed<Satisfaction>
Substitution::requirement(Expression pattern,
                          Optional<RebuiltRequires &> rebuilt)
{
    if (!AccessRules(context).requirement_allowed(pattern))
        return Satisfaction::Unsatisfied;
    switch (pattern.requirement_kind()) {
    /* [expr.prim.req.type]/1: "The enclosing requires-expression will
       evaluate to false if substitution of template arguments fails." */
    /* (an implied one may be an alias's argument that is an expansion) */
    case RequirementKind::Type:
        return type_requirement(pattern, rebuilt);
    /* [expr.prim.req.nested]/1: "The constraint-expression shall be
       satisfied ([temp.constr.decl]) by the substituted template
       arguments, if any." */
    case RequirementKind::Nested:
        return nested_requirement(pattern, rebuilt);
    case RequirementKind::Simple:
    case RequirementKind::Compound:
        break;
    }
    /* [expr.prim.req]/2: "Expressions appearing within a requirement-body
       are unevaluated operands" */
    Deeper operand_of(context.within.unevaluated);
    Restore<uint32_t> destroys(context.within.requirement_unevaluated,
                               context.within.unevaluated);
    Diagnostics::Trapped why(context);
    auto substituted = trapped(pattern.requirement_expression());
    if (!substituted)
        return substituted.failure();
    if (!*substituted) {
        explain_requirement(pattern, why);
        return Satisfaction::Unsatisfied;
    }
    Expression e = **substituted;
    bool waits = e.is_type_dependent() || e.is_value_dependent();
    requirement_waits = requirement_waits || waits;
    if (pattern.requirement_kind() == RequirementKind::Simple) {
        if (rebuilt)
            rebuilt->requirements.append(new (context) RequirementNode(
                pattern.where(), RequirementKind::Simple, e));
        return Satisfaction::Satisfied;
    }
    /* [expr.prim.req.compound]/1: "If the noexcept specifier is present,
       E shall not be a potentially-throwing expression ([except.spec])." */
    if (pattern.requirement_noexcept() && !waits) {
        auto throwing = ExpressionRules(context).potentially_throwing(e);
        if (!throwing)
            return throwing.failure();
        if (*throwing && explains_requirements) {
            DiagnosticText shown;
            Location end = context.written_requirement(pattern.where(), shown);
            context.note(end, "because '{}' may throw an exception",
                         shown.text());
        }
        if (*throwing)
            return Satisfaction::Unsatisfied;
    }
    Optional<Expression> constraint = pattern.requirement_constraint();
    if (!constraint) {
        if (rebuilt)
            rebuilt->requirements.append(new (context) RequirementNode(
                pattern.where(), e, pattern.requirement_noexcept(),
                none_value));
        return Satisfaction::Satisfied;
    }
    constraint = renumbered_constraint(*constraint);
    /* /1: the type-constraint's immediately-declared constraint for
       decltype((E)) */
    Specialization written =
        context.specialization(constraint->written_variable());
    Type named = context.bound_type(written.argument(0).type);
    if (!waits)
        named = decltype_of_expression(context, e);
    ScratchFrame<TemplateArgument> made(context.scratch);
    made.append(TemplateArgument::of_type(named));
    auto valid =
        substituted_complete_arguments(constraint->written_variable(), made, 1);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return Satisfaction::Unsatisfied;
    if (rebuilt) {
        made.set(0, written.argument(0));
        Expression kept = context.copy_written_values(
            new (context) VariableTemplateIdNode(
                constraint->where(), constraint->type(),
                Specializations(context).written(
                    written.of(), made.span(),
                    static_cast<uint16_t>(written.argument_count() -
                                          written.written_argument_count())),
                constraint->category(), constraint->written_qualifier()),
            *constraint);
        rebuilt->requirements.append(new (context) RequirementNode(
            pattern.where(), e, pattern.requirement_noexcept(), kept));
        made.set(0, TemplateArgument::of_type(named));
    }
    if (waits)
        return Satisfaction::Satisfied;
    if (auto refused = constrained_defaults(*constraint, made);
        !refused || *refused != Satisfaction::Satisfied)
        return refused;
    for (TemplateArgument argument : made)
        waits = waits || context.is_dependent(argument);
    if (waits) {
        requirement_waits = true;
        return Satisfaction::Satisfied;
    }
    Template concept_ =
        context.specialization(constraint->written_variable()).of();
    auto held =
        TemplateRules(context).concept_satisfied(concept_, made.span(), point);
    if (explains_requirements && held && !holds(*held)) {
        DiagnosticText shown;
        written_id(shown, *constraint, named);
        TemplateRules(context).explain_concept(
            TemplateRules(context).concept_id(concept_, made.span()),
            constraint->where(), "because", {shown.text(), shown.size()});
    }
    return held;
}

Analysed<bool> TemplateRules::alias_obligations_hold(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    for (TemplateArgument argument : arguments)
        if (context.is_dependent(argument))
            return true;
    return obligations_of_use(of, arguments, at, {});
}

Analysed<bool> TemplateRules::default_obligations_hold(
    Template of, uint32_t parameter,
    CheckedSpan<const TemplateArgument> earlier)
{
    OwnedArray<bool> used;
    for (uint32_t i = 0; i <= parameter; i++)
        used.append(i == parameter);
    return obligations_of_use(
        of, earlier, of.where(),
        {.declared = false, .defaults = {used.data(), used.size()}});
}

Analysed<bool>
TemplateRules::obligations_of_use(Template of,
                                  CheckedSpan<const TemplateArgument> arguments,
                                  Location at, ObligationsAsked asked)
{
    /* (a member template of a class template specialization's is its
       pattern's) */
    Template from = origin(of);
    if (from.obligation_count() == 0)
        return true;
    /* (the list is copied: the substitution moves the scratch frames) */
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : arguments)
        copied.append(argument);
    /* [class.access]/1: asked as the template's declaration does */
    EnteredScope declared_in(context, of.scope());
    Substitution substitution(
        context, at, of.depth(),
        CheckedSpan<const TemplateArgument>(copied.data(), copied.size()));
    (void)enclose(of, substitution);
    return obligations_valid(from, substitution, asked);
}

Analysed<bool> TemplateRules::obligations_valid(Template from,
                                                Substitution &substitution,
                                                ObligationsAsked asked)
{
    for (uint32_t i = 0; i < from.obligation_count(); i++) {
        Optional<uint32_t> default_of = from.obligation_default(i);
        bool applies = asked.declared;
        if (default_of)
            applies = *default_of < asked.defaults.size() &&
                      asked.defaults[*default_of];
        if (!applies)
            continue;
        auto valid = substitution.obligation_valid(from.obligation(i));
        if (!valid)
            return valid.failure();
        if (!*valid)
            return false;
    }
    return true;
}

Checked TemplateRules::parameter_constraints_hold(
    Template parameter, const ScratchFrame<TemplateArgument> &arguments,
    Location at)
{
    if (!parameter.constraint() || is_dependent(parameter, arguments))
        return done;
    UnexpandedPacks named;
    named.every = true;
    unexpanded_packs(context, *parameter.constraint(), named);
    for (const UnexpandedPack &one : named)
        if (one.parameter && one.parameter->depth != parameter.depth())
            return context.not_yet(at, "temp.names",
                                   "a constraint of a template "
                                   "template-parameter that names an "
                                   "enclosing template's parameter");
    return constraints_hold(parameter, arguments.span(), at);
}

Analysed<bool> TemplateRules::satisfies_constraints(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    Optional<Expression> constraint = origin(of).constraint();
    if (!constraint)
        return true;
    /* (kept: the evaluation may grow the caller's scratch frame) */
    OwnedArray<TemplateArgument> kept;
    for (TemplateArgument argument : arguments)
        kept.append(argument);
    auto satisfied =
        constraint_satisfied(*constraint, of, {kept.data(), kept.size()}, at);
    if (!satisfied)
        return satisfied.failure();
    return holds(*satisfied);
}

Checked TemplateRules::constraints_hold(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    Optional<Expression> constraint = origin(of).constraint();
    if (!constraint)
        return done;
    /* (kept: the evaluation may grow the caller's scratch frame, and the
       diagnostic reads them after it) */
    OwnedArray<TemplateArgument> kept;
    for (TemplateArgument argument : arguments)
        kept.append(argument);
    arguments = {kept.data(), kept.size()};
    uint32_t errors = context.errors();
    uint32_t explained = context.constraint_failures.assignments.size();
    auto satisfied = constraint_satisfied(*constraint, of, arguments, at);
    if (!satisfied) {
        /* [temp.constr.atomic]/3: the program is ill-formed, not the
           constraint unsatisfied: the error is in the constraint, so where
           the check was required is noted */
        if (context.errors() != errors)
            context.note(at,
                         "while checking constraint satisfaction for '{}' "
                         "required here",
                         of.name());
        return satisfied.failure();
    }
    if (holds(*satisfied))
        return done;
    const char *what = "class";
    if (of.templated() == DeclarationKind::Variable)
        what = "variable";
    if (of.templated() == DeclarationKind::TypeAlias)
        what = "alias";
    Specialization written =
        context.specialization(*Specializations(context)
                                    .written(of, arguments)
                                    .as_dependent_specialization());
    Optional<Failed> failed;
    if (of.parameter_position())
        failed = context.ill_formed(at, "temp.names",
                                    "constraints not satisfied for template "
                                    "template parameter '{}' [with {}]",
                                    of.name(), TemplateBindings{written});
    else
        failed = context.ill_formed(at, "temp.names",
                                    "constraints not satisfied for {} "
                                    "template '{}' [with {}]",
                                    what, of.name(), TemplateBindings{written});
    if (*satisfied == Satisfaction::UnsatisfiedByAssignment &&
        !context.is_trapping())
        explain_assignments(explained);
    else if (!context.is_trapping())
        explain_constraint(*constraint, of, written);
    return *failed;
}

} // namespace cplusplus::sema2
