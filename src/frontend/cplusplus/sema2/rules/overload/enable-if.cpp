/*
 * enable-if.cpp: [ext:gnu_attributes] clang's enable_if, see enable-if.h.
 */
#include "enable-if.h"
#include "../expression/constant-expression.h"
#include "../../context/evaluation/evaluator.h"
#include "../../context/expression-printer.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../expression/source-location.h"
#include "../template/templates.h"
#include "../template/unexpanded-packs.h"
#include "../basic/available.h"

namespace cplusplus::sema2
{

/* no parameter can change that it has no value: clang's "never produces a
   constant expression", of the violations that name what is not constant */
static bool is_never_constant(const EvaluationResult &result)
{
    if (result.status != EvaluationStatus::NotConstant)
        return false;
    if (result.variable)
        return result.variable->scope().kind() != ScopeKind::FunctionParameters;
    /* ([impl.clang]: the destruction of its temporaries, only a call's) */
    return result.violation == Violation::NonConstexprCall &&
           !(result.function && result.function->name().is_destructor());
}

Analysed<EnableIf> EnableIfRules::condition(SyntaxElement arguments,
                                            bool diagnosing)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(arguments, &items);
    const char *attribute = "enable_if";
    uint32_t expected = 2;
    if (diagnosing) {
        attribute = "diagnose_if";
        expected = 3;
    }
    for (SyntaxElement item : items)
        if (item.is(PreprocessingOpOrPunc::Ellipsis))
            return context.ill_formed(item, "temp.variadic",
                                      "attribute '{}' does not support "
                                      "argument pack expansion",
                                      attribute);
    /* [ext:clang_diagnose_if]: a fourth argument names the warning's
       group (libc++'s "nonnull") */
    uint32_t most = expected;
    if (diagnosing)
        most = 4;
    if (items.size() > most && diagnosing)
        return context.ill_formed(arguments, "ext:clang_diagnose_if",
                                  "'diagnose_if' attribute takes no more "
                                  "than 4 arguments");
    if (items.size() < expected || items.size() > most)
        return context.ill_formed(arguments, "ext:gnu_attributes",
                                  "'{}' attribute requires exactly {} "
                                  "arguments",
                                  attribute, ModelInteger{.value = expected});
    if (items.size() == 4 && !context.string_name(items[3]))
        return context.ill_formed(items[3], "ext:clang_diagnose_if",
                                  "expected string literal as argument of "
                                  "'diagnose_if' attribute");
    /* (glibc's writes it parenthesized) */
    auto message = context.string_name(syntax::without_parentheses(items[1]));
    if (!message)
        return context.ill_formed(items[1], "ext:gnu_attributes",
                                  "expected string literal as argument of "
                                  "'{}' attribute",
                                  attribute);
    Optional<Name> group;
    if (items.size() == 4)
        group = context.string_name(items[3]);
    uint8_t severity = 0;
    if (diagnosing) {
        if (context.spells(items[2], "\"error\""))
            severity = EnableIf::error;
        else if (context.spells(items[2], "\"warning\""))
            severity = EnableIf::warning;
        else
            return context.ill_formed(
                items[2], "ext:clang_diagnose_if",
                "'diagnose_if' attribute requires its third argument to be "
                "\"error\" or \"warning\"");
    }
    Location at = context.location(items[0]);
    ExpressionRules expressions(context);
    Restore<bool> as_written(context.nesting.condition, !diagnosing);
    auto written = expressions.expression(items[0]);
    if (!written)
        return written.failure();
    if (Checked checked = expanded(context, *written, at, "expression");
        !checked)
        return checked.failure();
    auto value = expressions.contextually_converted(at, *written);
    if (!value)
        return value.failure();
    if (!*value)
        return expressions.not_contextually_bool(at, *written);
    Expression e = **value;
    EnableIf made{.condition = e.index(),
                  .message = *message,
                  .group = group,
                  .same = {},
                  .function = none_value,
                  .severity = severity,
                  .other = none_value,
                  .parameters = none_value,
                  .dependent = e.is_type_dependent() || e.is_value_dependent(),
                  .next = none_value};
    if (made.dependent || diagnosing)
        return made;
    EvaluationResult known =
        Evaluator(context, EvaluationPurpose::Language)
            .condition(e, none_value,
                       context.parameter_list(context.parameters_start()), {});
    if (is_never_constant(known))
        return context.ill_formed(at, "ext:gnu_attributes",
                                  "'enable_if' attribute expression never "
                                  "produces a constant expression");
    return made;
}

/* whether `e` names a parameter of the scope `parameters`, or `this` */
static bool names_argument(Expression e, Scope parameters)
{
    if (e.kind() == ExpressionKind::This)
        return true;
    if (e.kind() == ExpressionKind::Name)
        return e.named().scope() == parameters;
    bool names = false;
    for (Expression operand : e.operands())
        names = names || names_argument(operand, parameters);
    return names;
}

/* a condition written in `parameters`'s scope when it sees them */
Analysed<EnableIf> EnableIfRules::parsed(SyntaxElement arguments,
                                         bool sees_parameters,
                                         Optional<Scope> parameters,
                                         bool diagnosing, Optional<Type> object)
{
    if (!sees_parameters)
        return condition(arguments, diagnosing);
    DeclaratorScope in(context, *parameters, object);
    if (!object)
        context.in_member_declarator = false;
    auto found = condition(arguments, diagnosing);
    if (!found)
        return found;
    EnableIf made = *found;
    made.parameters = parameters->index();
    made.of_call =
        names_argument(context.expression(made.condition), *parameters);
    return made;
}

Checked EnableIfRules::declared(const AttributeEffects &effects,
                                uint32_t before, DeclaratorMeaning &meaning)
{
    if (effects.condition_count && !meaning.function) {
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'enable_if' attribute only applies to functions");
        return done;
    }
    if (!meaning.function)
        return done;
    if (effects.condition_count > AttributeEffects::most_conditions)
        return context.not_yet(effects.at, "ext:gnu_attributes",
                               "this many enable_if attributes");
    TemplateRules templates(context);
    std::array<EnableIf, AttributeEffects::most_conditions> made{};
    Optional<Scope> parameters =
        context.parameter_list(meaning.parameters).declarator_scope();
    for (uint32_t i = 0; i < effects.condition_count; i++) {
        /* (clang: `this` is none of the prototype) */
        auto found = parsed(effects.conditions[i], i >= before && parameters,
                            parameters, false);
        if (!found)
            return found.failure();
        made[i] = *found;
    }
    Optional<Name> name;
    if (meaning.id.is_token())
        name = context.name(meaning.id);
    /* (linked from the last: each names the next) */
    Optional<EnableIfIndex> next;
    for (uint32_t i = effects.condition_count; i-- > 0;) {
        made[i].next = next;
        made[i].function = name;
        Expression e = context.expression(made[i].condition);
        bool first = true;
        for (auto k = context.last_condition(); k && first;
             k = context.enable_if(*k).other) {
            Optional<Name> other = context.enable_if(*k).function;
            if (name && other && !(*name == *other))
                continue;
            Equivalence same = templates.equivalent(
                e, context.expression(context.enable_if(*k).condition));
            if (same == Equivalence::Unknown)
                return context.not_yet(e.where(), "temp.over.link",
                                       "an enable_if condition compared with "
                                       "another of this form");
            if (same == Equivalence::Same) {
                made[i].same = *k;
                first = false;
            }
        }
        next = context.enable_if(made[i], first);
    }
    meaning.parameters.conditions = next;
    return diagnoses(effects, meaning.parameters);
}

/* the class a declarator in the current scope is a member's of */
static Optional<Class> declaring_class(Context &context)
{
    Scope around = context.scope().outside_template_parameters();
    if (context.friend_declarator || !around.owner())
        return none_value;
    return around.owner()->as_class();
}

Checked EnableIfRules::diagnoses(const AttributeEffects &effects,
                                 FunctionParameters &list)
{
    if (effects.diagnose_count > AttributeEffects::most_diagnoses)
        return context.not_yet(effects.at, "ext:clang_diagnose_if",
                               "this many diagnose_if attributes");
    Optional<Scope> parameters =
        context.parameter_list(list).declarator_scope();
    auto member_of = declaring_class(context);
    Optional<Type> object;
    if (member_of)
        object = Type::of_class(*member_of).qualified(list.object_cv);
    bool waits = member_of && !member_of->is_closure() && parameters &&
                 context.pending_diagnoses;
    /* (no overload differs by them) */
    std::array<EnableIf, AttributeEffects::most_diagnoses> made{};
    Optional<EnableIfIndex> diagnosed;
    for (uint32_t i = 0; i < effects.diagnose_count; i++) {
        if (waits) {
            made[i].unparsed = true;
            continue;
        }
        auto found = parsed(effects.diagnoses[i], static_cast<bool>(parameters),
                            parameters, true, object);
        /* (one in error says nothing of a call: a recovery point) */
        if (!found && (!found.diagnosed() || context.is_trapping()))
            return found.failure();
        made[i].unparsed = !found;
        if (found)
            made[i] = *found;
    }
    for (uint32_t i = effects.diagnose_count; i-- > 0;) {
        made[i].next = diagnosed;
        diagnosed = context.enable_if(made[i], false);
        if (waits)
            context.pending_diagnoses->append(
                {.condition = *diagnosed,
                 .arguments = effects.diagnoses[i],
                 .parameters = *parameters,
                 .object = *object});
    }
    list.diagnoses = diagnosed;
    return done;
}

void EnableIfRules::deferred_diagnoses(
    const OwnedArray<Context::DeferredDiagnosis> &deferred)
{
    for (const Context::DeferredDiagnosis &pending : deferred) {
        auto found = parsed(pending.arguments, true, pending.parameters, true,
                            pending.object);
        /* (one in error stays unparsed, and says nothing of a call) */
        if (!found)
            continue;
        EnableIf made = *found;
        made.next = context.enable_if(pending.condition).next;
        context.replace_enable_if(pending.condition, made);
    }
}

Checked EnableIfRules::instantiated(Function f)
{
    bool dependent = false;
    for (auto at = f.declared_parameters().conditions; at;
         at = context.enable_if(*at).next)
        dependent = dependent || context.enable_if(*at).dependent;
    for (auto at = f.declared_parameters().diagnoses; at;
         at = context.enable_if(*at).next)
        dependent = dependent || context.enable_if(*at).dependent;
    /* (a function local to a template keeps them dependent) */
    if (!dependent || (!f.specialization() && !f.instantiated_from()))
        return done;
    return TemplateRules(context).instantiate_conditions(f);
}

Analysed<Optional<EnableIf>>
EnableIfRules::first_false(Function f,
                           CheckedSpan<const Optional<Expression>> arguments)
{
    if (Checked known = instantiated(f); !known)
        return known.failure();
    return first_unmet(f, arguments);
}

Analysed<Optional<EnableIf>>
EnableIfRules::first_unmet(Function f,
                           CheckedSpan<const Optional<Expression>> arguments)
{
    ParameterList parameters = f.parameters();
    for (auto at = f.declared_parameters().conditions; at;
         at = context.enable_if(*at).next) {
        EnableIf asked = context.enable_if(*at);
        /* ([impl.clang]: a value-dependent one is not satisfied) */
        if (asked.dependent)
            return Optional<EnableIf>(asked);
        Optional<Scope> scope;
        if (asked.parameters)
            scope = context.scope_at(*asked.parameters);
        Expression e = context.expression(asked.condition);
        EvaluationResult result =
            Evaluator(context, EvaluationPurpose::Language)
                .condition(e, scope, parameters, arguments);
        if (result.status == EvaluationStatus::Unsupported)
            return context.not_yet(result.unsupported_at.value_or(e.where()),
                                   result.subclause, result.what);
        if (result.status == EvaluationStatus::NotConstant ||
            result.value == ConstantValue{})
            return Optional<EnableIf>(asked);
    }
    return Optional<EnableIf>();
}

Analysed<Optional<Expression>>
EnableIfRules::converted(Location at, Type parameter, Expression argument)
{
    Diagnostics::Trap trap(context);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = SyntaxElement(),
                  .place = at});
    auto value = initialization.copy_initialize(parameter, argument);
    if (value)
        return Optional<Expression>(*value);
    if (value.failure().why != Failure::Diagnosed)
        return value.failure();
    trap.answered();
    return Optional<Expression>();
}

Analysed<Optional<EnableIf>>
EnableIfRules::unsatisfied(Location at, Function f,
                           const ScratchFrame<Expression> &arguments)
{
    /* (the call evaluates the arguments; the condition only reads them) */
    Deeper unevaluated(context.within.unevaluated);
    OwnedArray<Optional<Expression>> given;
    uint32_t i = 0;
    for (Parameter parameter : f.parameters()) {
        Optional<Expression> argument;
        if (i < arguments.size()) {
            argument = arguments[i];
        } else {
            auto by_default =
                ExpressionRules(context).default_argument_of(f, i, f.where());
            if (!by_default)
                return by_default.failure();
            auto placed = SourceLocationRules(context).used_at(
                *by_default, context.within.callee_start.value_or(at));
            if (!placed)
                return placed.failure();
            argument = *placed;
        }
        i++;
        /* ([impl.clang]: of a value not known, in the template already) */
        if (argument->is_type_dependent() || argument->is_value_dependent()) {
            given.append(none_value);
            continue;
        }
        auto value = converted(at, parameter.type, *argument);
        if (!value)
            return value.failure();
        /* (clang names the first condition) */
        if (!*value)
            return Optional<EnableIf>(
                context.enable_if(*f.declared_parameters().conditions));
        given.append(*value);
    }
    uint32_t errors = context.errors();
    Checked known = instantiated(f);
    if (context.errors() != errors)
        TemplateRules(context).note_requested(f, at);
    if (!known)
        return known.failure();
    return first_unmet(f, {given.data(), given.size()});
}

/* [impl.clang]: whether the pointer `argument` is a constant that is null,
   one read from a const variable of such an initializer too */
bool EnableIfRules::is_null(Expression argument)
{
    for (;;) {
        Diagnostics::Trap quiet(context);
        auto value = InitializationRules(context).constant_value(argument);
        quiet.answered();
        if (value && *value)
            return **value == ConstantValue{};
        Expression read = written_expression(argument);
        if (read.kind() != ExpressionKind::Name)
            return false;
        auto variable = read.named().as_variable();
        if (!variable || !variable->type().as_pointer() ||
            !variable->type().is_const() || variable->type().is_volatile())
            return false;
        auto initializer = variable->initializer();
        if (!initializer || initializer->is_value_dependent())
            return false;
        argument = *initializer;
    }
}

/* [ext:gnu_attributes]: an alloc_align parameter's constant argument */
void EnableIfRules::alignment(Expression argument)
{
    if (argument.is_type_dependent() || argument.is_value_dependent())
        return;
    auto value = ConstantExpressionRules(context).evaluate(
        argument, ConstantExpressionRules::Report::Nothing);
    if (value && *value && !std::has_single_bit((**value).low))
        context.warning(beginning(argument), "non-power-of-two-alignment",
                        "requested alignment is not a power of 2");
}

/* [ext:gnu_attributes], [ext:clang_nullability]: a null argument of a
   parameter that shall have none, of a call that is evaluated: warned of
   at the argument, for an attribute that names none at the call's ) or the
   object constructed ([impl.clang]) */
void EnableIfRules::null_arguments(Location at, Function f,
                                   const ScratchFrame<Expression> &arguments)
{
    if (!f.declared_parameters().null_arguments || context.is_trapping() ||
        context.within.unevaluated)
        return;
    uint32_t i = 0;
    for (Parameter parameter : f.parameters()) {
        if (i == arguments.size())
            return;
        Expression argument = arguments[i++];
        if (parameter.alignment)
            alignment(argument);
        if (parameter.null_argument == NullArgument::Unsaid ||
            !argument.type().as_pointer() || argument.is_type_dependent() ||
            argument.is_value_dependent())
            continue;
        bool null = is_null(argument);
        Location place = beginning(argument);
        if (parameter.null_argument == NullArgument::Every) {
            place = at;
            if (!f.is_constructor())
                place = context.list_end(beginning(arguments[0]));
        }
        if (null)
            context.warning(place, "nonnull",
                            "null passed to a callee that requires a non-null "
                            "argument");
    }
}

Checked EnableIfRules::diagnose(Location at, Function f,
                                const ScratchFrame<Expression> &arguments,
                                Optional<Expression> object)
{
    null_arguments(at, f, arguments);
    if (!f.declared_parameters().diagnoses)
        return done;
    OwnedArray<Optional<Expression>> given;
    uint32_t parameters = f.parameters().size();
    for (uint32_t i = 0; i < arguments.size() && i < parameters; i++) {
        Expression argument = arguments[i];
        /* (a template's call: judged at instantiation) */
        if (argument.is_type_dependent() || argument.is_value_dependent())
            return done;
        given.append(argument);
    }
    if (object && (object->is_type_dependent() || object->is_value_dependent()))
        return done;
    return judged(at, f, {given.data(), given.size()}, object, true);
}

Checked EnableIfRules::diagnose_named(Location at, Function f)
{
    if (!f.declared_parameters().diagnoses)
        return done;
    return judged(at, f, {}, none_value, false);
}

/* the conditions of `f`, of a call or of its name alone */
Checked EnableIfRules::judged(Location at, Function f,
                              CheckedSpan<const Optional<Expression>> arguments,
                              Optional<Expression> object, bool called)
{
    if (Checked known = instantiated(f); !known)
        return known;
    ParameterList list = f.parameters();
    Deeper unevaluated(context.within.unevaluated);
    for (auto next = f.declared_parameters().diagnoses; next;
         next = context.enable_if(*next).next) {
        EnableIf asked = context.enable_if(*next);
        if (asked.unparsed || asked.dependent || (asked.of_call && !called))
            continue;
        Optional<Scope> scope;
        if (asked.parameters)
            scope = context.scope_at(*asked.parameters);
        Expression e = context.expression(asked.condition);
        EvaluationResult result =
            Evaluator(context, EvaluationPurpose::Language)
                .diagnosed(e, scope, list, arguments, object);
        if (result.status == EvaluationStatus::Unsupported)
            return context.not_yet(result.unsupported_at.value_or(e.where()),
                                   result.subclause, result.what);
        /* (not a constant expression: nothing is diagnosed) */
        if (result.status == EvaluationStatus::NotConstant ||
            result.value == ConstantValue{})
            continue;
        if (asked.severity == EnableIf::error) {
            Failed failed = context.ill_formed(at, "ext:clang_diagnose_if",
                                               "{}", *asked.message);
            context.note(e.where(),
                         "from 'diagnose_if' attribute on '{}':", f.name());
            return failed;
        }
        const char *group = "user-defined-warnings";
        size_t length = 0;
        if (asked.group)
            group = context.spelling(*asked.group, &length);
        context.warning(at, group, "{}", *asked.message);
    }
    return done;
}

Analysed<bool> EnableIfRules::always_enabled(Function f)
{
    auto found = first_false(f, {});
    if (!found)
        return found.failure();
    return !*found;
}

Checked EnableIfRules::addressable(Location at, Function f)
{
    if (Checked usable = available(context, at, f); !usable)
        return usable;
    if (Checked quiet = diagnose_named(at, f); !quiet)
        return quiet;
    /* [ext:gnu_attributes] (clang's words) */
    if (uint32_t sized = f.first_sized_parameter()) {
        Failed failed = context.ill_formed(
            at, "ext:gnu_attributes",
            "cannot take address of function '{}' because parameter {} has "
            "pass_object_size attribute",
            f.name(), ModelInteger{.value = sized});
        context.note(f.where(), "'{}' declared here", f.name());
        return failed;
    }
    if (!has_conditions(f))
        return done;
    auto always = always_enabled(f);
    if (!always)
        return always.failure();
    if (*always)
        return done;
    Failed failed = context.ill_formed(
        at, "ext:gnu_attributes",
        "cannot take address of function '{}' because it has one or more "
        "non-tautological enable_if conditions",
        f.name());
    context.note(f.where(), "'{}' declared here", f.name());
    return failed;
}

/* clang's compareEnableIfAttrs: one with conditions before one without;
   of two that have them, the one with the other's and more; different ones:
   neither */
int EnableIfRules::order(Function f, Function g) const
{
    auto mine = f.declared_parameters().conditions;
    auto other = g.declared_parameters().conditions;
    while (mine && other) {
        const EnableIf &one = context.enable_if(*mine);
        const EnableIf &two = context.enable_if(*other);
        if (!(one.same == two.same))
            return 0;
        mine = one.next;
        other = two.next;
    }
    int more = static_cast<int>(mine.has_value()) -
               static_cast<int>(other.has_value());
    if (more)
        return more;
    /* [ext:gnu_attributes]: of two otherwise alike, the one with a
       sized parameter */
    return static_cast<int>(f.first_sized_parameter() != 0) -
           static_cast<int>(g.first_sized_parameter() != 0);
}

} // namespace cplusplus::sema2
