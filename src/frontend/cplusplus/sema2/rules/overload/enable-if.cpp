/*
 * enable-if.cpp: [ext:gnu_attributes] clang's enable_if, see enable-if.h.
 */
#include "enable-if.h"
#include "../../context/evaluation/evaluator.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"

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
    return result.violation == Violation::NonConstexprCall;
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
    auto written = expressions.expression(items[0]);
    if (!written)
        return written.failure();
    auto value = expressions.contextually_converted(at, *written);
    if (!value)
        return value.failure();
    if (!*value)
        return expressions.not_contextually_bool(at, *written);
    Expression e = **value;
    EnableIf made{.condition = e.index(),
                  .message = *message,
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

/* a condition written in `parameters`'s scope when it sees them */
Analysed<EnableIf> EnableIfRules::parsed(SyntaxElement arguments,
                                         bool sees_parameters,
                                         Optional<Scope> parameters,
                                         bool diagnosing)
{
    if (!sees_parameters)
        return condition(arguments, diagnosing);
    DeclaratorScope in(context, *parameters, none_value);
    auto found = condition(arguments, diagnosing);
    if (!found)
        return found;
    EnableIf made = *found;
    made.parameters = parameters->index();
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
    if (effects.diagnose_count > AttributeEffects::most_diagnoses)
        return context.not_yet(effects.at, "ext:clang_diagnose_if",
                               "this many diagnose_if attributes");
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
    /* [ext:clang_diagnose_if]: no overload differs by them */
    std::array<EnableIf, AttributeEffects::most_diagnoses> diagnoses{};
    Optional<EnableIfIndex> diagnosed;
    for (uint32_t i = 0; i < effects.diagnose_count; i++) {
        auto found = parsed(effects.diagnoses[i], static_cast<bool>(parameters),
                            parameters, true);
        if (!found)
            return found.failure();
        diagnoses[i] = *found;
    }
    for (uint32_t i = effects.diagnose_count; i-- > 0;) {
        diagnoses[i].next = diagnosed;
        diagnosed = context.enable_if(diagnoses[i], false);
    }
    meaning.parameters.diagnoses = diagnosed;
    return done;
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
    if (!dependent)
        return done;
    if (!f.specialization() && !f.instantiated_from())
        return context.not_yet(f.where(), "ext:gnu_attributes",
                               "a call that asks a template's enable_if "
                               "condition");
    return TemplateRules(context).instantiate_conditions(f);
}

Analysed<Optional<EnableIf>>
EnableIfRules::first_false(Function f,
                           CheckedSpan<const Optional<Expression>> arguments)
{
    if (Checked known = instantiated(f); !known)
        return known.failure();
    ParameterList parameters = f.parameters();
    for (auto at = f.declared_parameters().conditions; at;
         at = context.enable_if(*at).next) {
        EnableIf asked = context.enable_if(*at);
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
    Restore<uint32_t> unevaluated(context.within.unevaluated,
                                  context.within.unevaluated + 1);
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
            argument = *by_default;
        }
        i++;
        if (argument->is_type_dependent() || argument->is_value_dependent())
            return context.not_yet(argument->where(), "ext:gnu_attributes",
                                   "an enable_if condition of a dependent "
                                   "argument");
        auto value = converted(at, parameter.type, *argument);
        if (!value)
            return value.failure();
        /* (clang names the first condition) */
        if (!*value)
            return Optional<EnableIf>(
                context.enable_if(*f.declared_parameters().conditions));
        given.append(*value);
    }
    return first_false(f, {given.data(), given.size()});
}

Checked EnableIfRules::diagnose(Location at, Function f,
                                const ScratchFrame<Expression> &arguments)
{
    if (!f.declared_parameters().diagnoses)
        return done;
    if (Checked known = instantiated(f); !known)
        return known;
    OwnedArray<Optional<Expression>> given;
    uint32_t parameters = f.parameters().size();
    for (uint32_t i = 0; i < arguments.size() && i < parameters; i++) {
        Expression argument = arguments[i];
        /* (a template's call: judged at instantiation) */
        if (argument.is_type_dependent() || argument.is_value_dependent())
            return done;
        given.append(argument);
    }
    ParameterList list = f.parameters();
    Restore<uint32_t> unevaluated(context.within.unevaluated,
                                  context.within.unevaluated + 1);
    for (auto next = f.declared_parameters().diagnoses; next;
         next = context.enable_if(*next).next) {
        EnableIf asked = context.enable_if(*next);
        Optional<Scope> scope;
        if (asked.parameters)
            scope = context.scope_at(*asked.parameters);
        Expression e = context.expression(asked.condition);
        EvaluationResult result =
            Evaluator(context, EvaluationPurpose::Language)
                .condition(e, scope, list, {given.data(), given.size()});
        if (result.status == EvaluationStatus::Unsupported)
            return context.not_yet(result.unsupported_at.value_or(e.where()),
                                   result.subclause, result.what);
        /* (not a constant expression: nothing is diagnosed) */
        if (result.status == EvaluationStatus::NotConstant ||
            result.value == ConstantValue{})
            continue;
        if (asked.severity == EnableIf::error)
            return context.ill_formed(at, "ext:clang_diagnose_if", "{}",
                                      *asked.message);
        context.warning(at, "user-defined-warnings", "{}", *asked.message);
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

Checked available(Context &context, Location at, Declaration used)
{
    if (!used.asks(SymbolRequest::Unavailable) || context.within.unavailable)
        return done;
    if (auto in = context.enclosing_function();
        in && in->asks(SymbolRequest::Unavailable))
        return done;
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
        if (auto owner = s->owner(); owner && owner->as_class() &&
                                     owner->asks(SymbolRequest::Unavailable))
            return done;
    /* (whether it makes a substitution fail) */
    if (context.is_trapping())
        return context.not_yet(at, "ext:gnu_attributes",
                               "an unavailable declaration in a substitution");
    /* (clang names a constructor by its class) */
    Name name = used.name();
    if (auto f = used.as_function(); f && f->is_constructor())
        name = Declaration(*f->object_class()).name();
    Optional<Name> message = used.unavailable_message();
    Optional<Failed> failed;
    if (message)
        failed = context.ill_formed(at, "ext:gnu_attributes",
                                    "'{}' is unavailable: {}", name, *message);
    else
        failed = context.ill_formed(at, "ext:gnu_attributes",
                                    "'{}' is unavailable", name);
    context.note(used.where(),
                 "'{}' has been explicitly marked unavailable here", name);
    return *failed;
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
