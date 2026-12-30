/*
 * statement-substitution.cpp: [temp.inst] the statements of a pattern's
 * body, each made again by the rule of its form: its declarations bound to
 * the instantiation's (instance-bindings.cpp) and their initializers
 * analysed with the types they have there.
 */
module;

#include <utility>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :context;
import :rules_template;
import :rules_expression;
import :rules_basic;
import :rules_class;
import :rules_declaration;
import :rules_initialization;
import :rules_overload;
import :rules_statement;

extern "C++" {

namespace cplusplus::sema
{

/* whether no statement after one of this kind names what it declares: a
   failed statement's declarations have no counterpart to be substituted
   for, so only past such a one does an instantiated block go on */
static bool declares_nothing_after(StatementKind kind)
{
    switch (kind) {
    case StatementKind::Compound:
    case StatementKind::Return:
    case StatementKind::Expression:
    case StatementKind::If:
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::RangeFor:
    case StatementKind::Switch:
    case StatementKind::Try:
    case StatementKind::Assembly:
        return true;
    default:
        return false;
    }
}

/* whether a statement or what it declares waits for template arguments: those
   of a generic lambda's operator() in an instantiation */
struct DependentStatements {
    bool found = false;
    void add(Optional<Expression> e)
    {
        found = found || (e && e->is_value_dependent());
    }
    void operator()(Statement s)
    {
        if (s.kind() == StatementKind::Declaration)
            for (Variable v : s.variables()) {
                found = found || v.type().is_dependent();
                add(v.initializer());
            }
        each_in_header(s, *this);
        each_substatement(s, *this);
    }
};

/* [ext:gnu_statement_expressions]: its statements substituted */
Analysed<Expression> Substitution::statement_expression(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    StatementRules statements(context);
    BlockScope whole(context);
    context.restrict_entry(ScopeEntry::StatementExpression);
    BlockScope block(context);
    ScratchFrame<Statement> made(context.scratch);
    Optional<Statement> last;
    Failures failed;
    uint32_t left = pattern.body().statements().size();
    for (Statement s : pattern.body().statements()) {
        if (last)
            made.append(*last);
        last = none_value;
        /* (the last one's value is not discarded) */
        keeps_value = --left == 0;
        auto one = statement(s);
        if (!one) {
            failed.add(one.failure());
            if (!declares_nothing_after(s.kind()))
                break;
            continue;
        }
        last = *one;
    }
    if (failed)
        return failed.failed();
    if (last && last->kind() == StatementKind::Expression && last->operand()) {
        auto value = statements.block_value(*last->operand());
        if (!value)
            return value.failure();
        last = Statement(new (context)
                             ExpressionStatementNode(last->where(), *value));
    }
    if (last)
        made.append(*last);
    Statement body = new (context) CompoundNode(pattern.body().where(), made);
    DependentStatements dependent;
    dependent(body);
    return statements.block_expression(at, body, dependent.found);
}

/* [stmt.pre]/4: a condition contextually converted to bool, which the
   pattern left unconverted when it was dependent */
Analysed<Expression> Substitution::condition(Expression pattern)
{
    auto made = expression(pattern);
    if (!made)
        return made.failure();
    if (!pattern.is_type_dependent())
        return *made;
    auto converted =
        ExpressionRules(context).contextually_converted(pattern.where(), *made);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.ill_formed(pattern.where(), "conv",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  made->type());
    return **converted;
}

Analysed<Optional<Statement>>
Substitution::optional(Optional<Statement> pattern)
{
    if (!pattern)
        return Optional<Statement>();
    auto made = statement(*pattern);
    if (!made)
        return made.failure();
    return Optional<Statement>(*made);
}

Analysed<Optional<Expression>>
Substitution::optional(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [dcl.spec.auto]/12: the return type of the function instantiated is
   deduced from the return statements made */
bool Substitution::deduces_return() const
{
    auto f = context.enclosing_function();
    return f && f->declared_return_type().has_placeholder();
}

/* [dcl.spec.auto]/4: "the expression-list shall be a single
   assignment-expression", once its expansion is instantiated */
Analysed<Expression> Substitution::deducing(Expression pattern, Location at,
                                            Name name, bool capture)
{
    if (pattern.kind() != ExpressionKind::Dependent ||
        pattern.dependent_form() != DependentForm::Expansion)
        return expression(pattern);
    ScratchFrame<Expression> elements(context.scratch);
    if (Checked made = expand(pattern, elements); !made)
        return made.failure();
    if (elements.size() == 1)
        return elements[0];
    if (capture && elements.empty())
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "initializer missing for lambda capture "
                                  "'{}'",
                                  name);
    if (capture)
        return context.ill_formed(elements[1].where(),
                                  "expr.prim.lambda.capture",
                                  "initializer for lambda capture '{}' "
                                  "contains multiple expressions",
                                  name);
    if (elements.empty())
        return context.ill_formed(at, "dcl.spec.auto",
                                  "initializer for variable '{}' with type "
                                  "'auto' is empty",
                                  name);
    return context.ill_formed(elements[1].where(), "dcl.spec.auto",
                              "initializer for variable '{}' with type 'auto' "
                              "contains multiple expressions",
                              name);
}

/* [dcl.constexpr]/6: "A constexpr specifier used in an object declaration
   declares the object as const": the type deduced for `pattern` too */
Type Substitution::declared_const(Variable pattern, Type type) const
{
    if (!pattern.is_constexpr() || type.as_reference())
        return type;
    return context.qualified(type, {.const_ = true});
}

/* [dcl.spec.auto]/1: a variable whose placeholder type this instantiation
   deduces: its type, and its initializer converted to it */
Analysed<Substitution::Deduced> Substitution::deduced(Variable pattern)
{
    Location at = pattern.where();
    auto written = type(pattern.declared_type());
    if (!written)
        return written.failure();
    if (!*written)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    /* [dcl.type.class.deduct]/1: initialized as the class deduced */
    if ((*written)->as_deduced_class()) {
        auto made = initializer(*pattern.initializer());
        if (!made)
            return made.failure();
        if (made->type().is_dependent())
            return context.not_yet(at, "temp.inst",
                                   "a placeholder type still dependent once "
                                   "instantiated");
        Type of = context.qualified(context.unqualified(made->type()),
                                    (*written)->qualifiers());
        return Deduced{.type = declared_const(pattern, of),
                       .initializer = *made};
    }
    auto value = deducing(*pattern.initializer(), at, pattern.name(), false);
    if (value)
        value = OverloadedAddress(context).settled(*value);
    if (!value)
        return value.failure();
    auto found = PlaceholderRules(context).deduced_type(at, pattern.name(),
                                                        **written, *value);
    if (!found)
        return found.failure();
    /* ([temp.mem]: within an enclosing template still) */
    if (found->completed.is_dependent())
        return context.not_yet(at, "temp.inst",
                               "a placeholder type still dependent once "
                               "instantiated");
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto converted = initialization.initialize_deduced(
        found->completed, *value, pattern.is_directly_initialized());
    if (!converted)
        return converted.failure();
    return Deduced{.type = declared_const(pattern, found->completed),
                   .initializer = *converted};
}

Analysed<Statement> Substitution::statement(Statement pattern)
{
    Restore<bool> empty(empty_arrays, true);
    const bool kept = std::exchange(keeps_value, false);
    Location at = pattern.where();
    switch (pattern.kind()) {
    case StatementKind::Compound: {
        /* [basic.scope.block]: its own block scope */
        BlockScope block(context);
        uint32_t unused = context.unused_values.size();
        uint32_t locals = context.local_variables.size();
        uint32_t errors = context.errors();
        ScratchFrame<Statement> made(context.scratch);
        Failures failed;
        /* (past a type that is invalid, what it was to declare is missing:
           only the other types named are still checked) */
        bool only_types = false;
        for (Statement s : pattern.statements()) {
            bool of_types = s.kind() == StatementKind::StaticAssert &&
                            !s.assertion_written();
            if (only_types && !of_types)
                continue;
            if (!only_types)
                told.truncate(0);
            only_initializers = false;
            auto one = statement(s);
            if (Checked checked =
                    ConstantExpressionRules(context).check_invocations(
                        context.enclosing_function());
                !checked)
                failed.add(checked.failure());
            if (!one) {
                failed.add(one.failure());
                if (of_types && !context.is_trapping() &&
                    one.failure().why == Failure::Diagnosed) {
                    only_types = true;
                    continue;
                }
                bool declared = declares_nothing_after(s.kind()) ||
                                (s.kind() == StatementKind::Declaration &&
                                 only_initializers &&
                                 one.failure().why == Failure::Diagnosed);
                if (!declared)
                    break;
                continue;
            }
            made.append(*one);
        }
        /* (the function's body) */
        bool of_function = context.scope().enclosing()->kind() ==
                           ScopeKind::FunctionParameters;
        if (of_function)
            StatementRules(context).unused_values(unused);
        if (of_function)
            StatementRules(context).unused_variables(locals, errors);
        if (of_function)
            if (Checked checked =
                    ConstantExpressionRules(context).check_addressed(
                        context.enclosing_function());
                !checked)
                failed.add(checked.failure());
        if (failed)
            return failed.failed();
        Statement compound =
            new (context) CompoundNode(at, made, pattern.block_end());
        /* [stmt.goto], [stmt.dcl]/3 */
        if (of_function)
            if (Checked checked = StatementRules(context).check_jumps(true);
                !checked)
                return checked.failure();
        return compound;
    }
    case StatementKind::Return:
    case StatementKind::Expression: {
        auto operand = optional(pattern.operand());
        if (!operand)
            return operand.failure();
        if (pattern.kind() == StatementKind::Return) {
            /* [stmt.return.coroutine]: S, made already */
            if (auto returned = pattern.operand();
                returned && returned->kind() == ExpressionKind::Dependent &&
                returned->dependent_form() == DependentForm::Suspend &&
                returned->dependent_operator() ==
                    static_cast<uint8_t>(CoroutineKeyword::Return))
                return Statement(new (context) ReturnNode(at, *operand));
            Analysed<Statement> made =
                Statement(new (context) ReturnNode(at, *operand));
            /* [stmt.return]/2: without an operand, or with one of type
               void, as the return type made allows */
            if (deduces_return() || !*operand || (*operand)->type().is_void())
                made = StatementRules(context).returned(at, *operand, false);
            else if (Checked outlives = DanglingRules(context).returned(
                         *context.enclosing_return_type(), **operand);
                     !outlives)
                return outlives.failure();
            if (!made || !pattern.is_musttail())
                return made;
            return StatementRules(context).tail_return(*made);
        }
        if (!*operand)
            return new (context) ExpressionStatementNode(at, none_value);
        auto discarded = ExpressionRules(context).discarded(**operand);
        if (!discarded)
            return discarded.failure();
        if (!kept)
            StatementRules(context).unused_result(**operand);
        return new (context) ExpressionStatementNode(at, *discarded);
    }
    case StatementKind::Declaration:
        return declaration_statement(pattern);
    case StatementKind::If: {
        BlockScope block(context);
        ScopeEntry entry = ScopeEntry::Free;
        if (pattern.is_constexpr_if())
            entry = ScopeEntry::ConstexprIf;
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto condition_made = condition(pattern.condition());
        if (!condition_made)
            return condition_made.failure();
        /* [temp.inst]/1, [stmt.if]/2: the discarded substatement is not
           instantiated */
        if (pattern.is_constexpr_if() &&
            !condition_made->is_value_dependent()) {
            StatementRules statements(context);
            auto held = statements.constexpr_if_value(*condition_made);
            if (!held)
                return held.failure();
            Optional<Statement> written = pattern.else_statement();
            if (*held)
                written = pattern.then_statement();
            auto taken = substatement(written, entry);
            if (!taken)
                return taken.failure();
            return statements.constexpr_if_taken(at, *init, *taken);
        }
        /* (the substatement constant evaluation executes is an immediate
           function context, [expr.const]/13) */
        Context::Nesting inner = context.nesting;
        inner.immediate = inner.immediate || pattern.is_consteval_if();
        Analysed<Optional<Statement>> then = Failed{Failure::Diagnosed};
        {
            Restore<Context::Nesting> nesting(context.nesting, inner);
            then = substatement(pattern.then_statement(), entry);
        }
        if (!then)
            return then.failure();
        auto otherwise = substatement(pattern.else_statement(), entry);
        if (!otherwise)
            return otherwise.failure();
        if (pattern.is_consteval_if())
            return new (context)
                ConstevalIfNode(at, *condition_made, **then, *otherwise);
        return new (context)
            IfNode(at, *init, *condition_made, **then, *otherwise,
                   pattern.is_constexpr_if(), pattern.likelihood());
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto declared = optional(pattern.condition_declaration());
        if (!declared)
            return declared.failure();
        Optional<Expression> loop_condition;
        if (auto written = pattern.loop_condition()) {
            auto made = condition(*written);
            if (!made)
                return made.failure();
            loop_condition = *made;
        }
        auto increment = optional(pattern.increment());
        if (!increment)
            return increment.failure();
        if (*increment) {
            auto discarded = ExpressionRules(context).discarded(**increment);
            if (!discarded)
                return discarded.failure();
            StatementRules(context).unused_result(**increment);
            increment = Optional<Expression>(*discarded);
        }
        auto body = substatement(pattern.body(), ScopeEntry::Free);
        if (!body)
            return body.failure();
        if (*declared)
            return new (context)
                ConditionLoopNode(pattern.kind(), at, **declared,
                                  *loop_condition, *increment, **body);
        return new (context) LoopNode(pattern.kind(), at, *init, loop_condition,
                                      *increment, **body);
    }
    case StatementKind::Switch: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto given = expression(*pattern.loop_condition());
        if (!given)
            return given.failure();
        StatementRules statements(context);
        Expression switched = *given;
        if (pattern.loop_condition()->is_type_dependent()) {
            auto promoted = statements.switch_condition(at, switched);
            if (!promoted)
                return promoted.failure();
            switched = *promoted;
        }
        Type switch_type = switched.type().unqualified();
        Restore<Context::Nesting> nesting(
            context.nesting, statements.switch_nesting(switch_type));
        auto body = substatement(pattern.body(), ScopeEntry::Free);
        if (!body)
            return body.failure();
        if (Checked distinct = statements.distinct_cases(**body, switch_type);
            !distinct)
            return distinct.failure();
        return new (context) LoopNode(StatementKind::Switch, at, *init,
                                      switched, none_value, **body);
    }
    case StatementKind::Case: {
        StatementRules statements(context);
        if (Checked checked = statements.jump_into_scope(at); !checked)
            return checked.failure();
        auto value = case_constant(pattern.case_expression());
        if (!value)
            return value.failure();
        auto last = case_constant(pattern.case_last_expression());
        if (!last)
            return last.failure();
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context) CaseNode(at, *value, *last, *labeled);
    }
    /* [except.pre] */
    case StatementKind::Try: {
        if (Checked allowed = exceptions_available(context, at, "try");
            !allowed)
            return allowed.failure();
        auto body = substatement(pattern.body(), ScopeEntry::Try);
        if (!body)
            return body.failure();
        ScratchFrame<Statement> handlers(context.scratch);
        /* (each handler's errors are its own) */
        Failures failed;
        for (Statement one : pattern.handlers()) {
            auto made = statement(one);
            if (!made) {
                failed.add(made.failure());
                continue;
            }
            handlers.append(*made);
        }
        bool of_function =
            context.scope().kind() == ScopeKind::FunctionParameters;
        if (of_function)
            if (Checked checked =
                    ConstantExpressionRules(context).check_addressed(
                        context.enclosing_function());
                !checked)
                failed.add(checked.failure());
        if (failed)
            return failed.failed();
        if (of_function)
            if (Checked checked = StatementRules(context).check_jumps(true);
                !checked)
                return checked.failure();
        return new (context) TryNode(at, **body, handlers);
    }
    case StatementKind::Handler: {
        BlockScope block(context);
        context.restrict_entry(ScopeEntry::Handler);
        Optional<Variable> variable;
        /* (its type as written, decided now: a member class of the current
           instantiation is each instantiation's own too) */
        if (auto written = pattern.caught_type();
            written && written->is_instantiation_dependent()) {
            auto type_made = type(*written);
            if (!type_made)
                return type_made.failure();
            if (!*type_made)
                return context.ill_formed(at, "except.handle",
                                          "a handler's type invalid with the "
                                          "template's arguments");
            Location place = at;
            Optional<Name> name;
            auto declared = pattern.caught_variable();
            if (declared) {
                place = declared->where();
                name = declared->name();
            }
            auto caught =
                StatementRules(context).caught(place, **type_made, name);
            if (!caught)
                return caught.failure();
            if (declared && caught->variable)
                rename(*declared, *caught->variable);
            auto body = statement(pattern.body());
            if (!body)
                return body.failure();
            return new (context)
                HandlerNode(at, caught->type, caught->variable, *body);
        }
        if (auto declared = pattern.caught_variable()) {
            Variable instance = declared_instance(*declared, declared->type());
            context.initialize_variable(instance, *declared->initializer());
            variable = instance;
        }
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return new (context)
            HandlerNode(at, pattern.caught_type(), variable, *body);
    }
    /* [stmt.label]: the instantiation's own labels, of the same names */
    case StatementKind::Label: {
        auto placed =
            StatementRules(context).placed_label(pattern.label().name(), at);
        if (!placed)
            return placed.failure();
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context)
            LabelNode(StatementKind::Label, at, *placed, *labeled);
    }
    case StatementKind::LocalLabel: {
        Label made = context.make_label(pattern.label().name(), at, true);
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context)
            LabelNode(StatementKind::LocalLabel, at, made, *labeled);
    }
    case StatementKind::Goto: {
        StatementRules statements(context);
        return statements.jump_to(
            at, statements.label_named(pattern.label().name(), at, false));
    }
    case StatementKind::Assume: {
        auto operand = expression(*pattern.operand());
        if (!operand)
            return operand.failure();
        return StatementRules(context).assume(at, *operand, false);
    }
    case StatementKind::Assembly: {
        StatementRules statements(context);
        Assembly assembly = pattern.assembly();
        ScratchFrame<AssemblyPart> parts(context.scratch);
        Failures failed;
        for (AssemblyPart part : assembly.parts()) {
            if (part.operand) {
                auto operand = expression(*part.operand);
                if (!operand) {
                    failed.add(operand.failure());
                    continue;
                }
                part.operand = *operand;
            }
            if (part.label)
                part.label =
                    statements.label_named(part.label->name(), at, false);
            parts.append(part);
        }
        if (failed)
            return failed.failed();
        return statements.assembly(at, assembly.form(), parts);
    }
    case StatementKind::ComputedGoto: {
        auto target = expression(*pattern.operand());
        if (!target)
            return target.failure();
        return StatementRules(context).jump_through(at, *target);
    }
    case StatementKind::RangeFor:
        return range_for(pattern);
    case StatementKind::Fallthrough:
        context.fallthroughs++;
        return new (context) JumpNode(pattern.kind(), at);
    case StatementKind::Break:
    case StatementKind::Continue:
        return new (context) JumpNode(pattern.kind(), at);
    /* [temp.res]/8: evaluated with this instantiation's arguments */
    case StatementKind::StaticAssert: {
        auto condition = expression(pattern.assertion());
        if (condition && condition->is_value_dependent())
            return new (context)
                StaticAssertNode(at, *condition, pattern.assertion_written());
        /* (clang goes on past a condition that is false, not past an invalid
           one, nor what a declaration's implied check found invalid, which is
           used below it) */
        if (!condition)
            return condition.failure();
        if (Checked valid = implied_types_valid(pattern, *condition); !valid)
            return valid.failure();
        Checked held = StaticAssertRules(context).instantiated_assertion(
            pattern.assertion_written(), *condition, at);
        /* (one written that failed: as in StatementRules::statement()) */
        if (!held && (!pattern.assertion_written() || context.is_trapping() ||
                      held.failure().why != Failure::Diagnosed))
            return held.failure();
        return new (context) ExpressionStatementNode(at, none_value);
    }
    }
    return context.not_yet(at, "temp.inst", "this statement instantiated");
}

/* [temp.res]/8 of the types a statement of the template names (ImpliedChecks),
   which `held`, their check's value, says are not all valid: each that is not
   is told of once in a block (one for no reason that is kept: the first) */
Checked Substitution::implied_types_valid(Statement pattern, Expression held)
{
    Expression asserted = pattern.assertion();
    if (pattern.assertion_written() || context.is_trapping() ||
        asserted.kind() != ExpressionKind::Requires)
        return done;
    auto valid = InitializationRules(context).constant_value(held);
    if (!valid)
        return valid.failure();
    if (*valid && !(**valid == ConstantValue{}))
        return done;
    Failures failures;
    for (Expression requirement : asserted.operands()) {
        if (requirement.requirement_kind() != RequirementKind::Type)
            continue;
        ScratchFrame<Type> types(context.scratch);
        auto made =
            expand_parameter(requirement.requirement_type(), types, false);
        if (!made)
            failures.add(made.failure());
        if (!made || *made)
            continue;
        bool repeated = !told.empty() &&
                        context.invalidity.cause == Invalidity::Cause::Unknown;
        for (const Invalidity &before : told)
            repeated = repeated || before.same_part(context.invalidity);
        if (repeated)
            continue;
        told.append(context.invalidity);
        failures.add(invalid_type(context, requirement.where(), "temp.names",
                                  "constraints not satisfied for an alias "
                                  "template named here"));
    }
    if (failures)
        return failures.failed();
    return done;
}

Analysed<Expression> Substitution::initializer(Expression pattern)
{
    /* [ext:gnu_zero_length_array]: no overload's signature, whose bound of
       zero is a deduction failure ([temp.deduct]/11) */
    Restore<bool> empty(empty_arrays, true);
    Optional<Expression> kept;
    if (auto asked = context.initializer_check(pattern)) {
        auto held = expression(*asked);
        if (!held)
            return held.failure();
        if (held->is_value_dependent())
            kept = *held;
        else if (Checked holds =
                     StaticAssertRules(context).instantiated_assertion(
                         0, *held, pattern.where());
                 !holds)
            return holds.failure();
    }
    auto made = expression(pattern);
    /* (a dependent one goes on to what was made) */
    if (made && kept)
        context.record_initializer_check(*made, *kept);
    return made;
}

/* [stmt.select]/2, [stmt.iter]/2: a substatement, a block scope */
Analysed<Optional<Statement>>
Substitution::substatement(Optional<Statement> pattern, ScopeEntry entry)
{
    BlockScope block(context);
    context.restrict_entry(entry);
    return optional(pattern);
}

/* [stmt.switch]/2: a case's constant of the instantiation's switch */
Analysed<Optional<Expression>>
Substitution::case_constant(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    auto constant = StatementRules(context).case_constant(
        *made, *context.nesting.switch_type);
    if (!constant)
        return constant.failure();
    return Optional<Expression>(*constant);
}

/* [dcl.spec.auto]/1: of the types a placeholder is deduced for */
static bool has_placeholder(Type type)
{
    if (auto reference = type.as_reference())
        return has_placeholder(reference->referred());
    if (auto pointer = type.as_pointer())
        return has_placeholder(pointer->pointee());
    return type.is_placeholder() || type.as_deduced_class();
}

/* [stmt.ranged]: what the statement is equivalent to, of the range the
   arguments make */
Analysed<Statement> Substitution::range_for(Statement pattern)
{
    Location at = pattern.where();
    BlockScope block(context);
    auto range = expression(pattern.range());
    if (!range)
        return range.failure();
    Variable variable = pattern.range_variable();
    auto declared = type(pattern.range_declared_type());
    if (!declared)
        return declared.failure();
    if (!*declared)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    NamedDeclaration again{.at = variable.where(),
                           .id = {},
                           .name = variable.name(),
                           .type = **declared,
                           .placeholder = has_placeholder(**declared),
                           .constexpr_ = variable.is_constexpr()};
    if (range->is_type_dependent())
        return context.not_yet(at, "temp.inst",
                               "a range-based for instantiated with a "
                               "dependent range");
    if (pattern.range_awaits())
        if (Checked started = CoroutineRules(context, at).awaiting(); !started)
            return started.failure();
    RangeForRules loop(context, range->where(), pattern.range_awaits());
    if (Checked begun = loop.begin(*range); !begun)
        return begun.failure();
    BlockScope iteration(context);
    /* [dcl.struct.bind]: the bindings follow their variable */
    ScratchFrame<Variable> bound(context.scratch);
    bool following = true;
    for (Declaration d : variable.scope().members_after(variable)) {
        auto binding = d.as_variable();
        following = following && binding && binding->binding();
        if (following)
            bound.append(*binding);
    }
    ScratchFrame<BoundName> names(context.scratch);
    /* (one no argument changes: the template's definition says it is unused) */
    bool awaited = pattern.range().is_type_dependent();
    for (Variable binding : bound)
        names.append({.name = binding.name(),
                      .where = binding.where(),
                      .pack = names_pack(binding),
                      .maybe_unused = binding.is_referenced() || !awaited,
                      .advice = binding.use_advice()});
    if (names.empty()) {
        auto one_element = loop.element(again);
        if (!one_element)
            return one_element.failure();
        rename(variable, *one_element);
        named_as(variable, *one_element);
    } else {
        if (Checked made = loop.bindings(variable.where(), **declared, names);
            !made)
            return made.failure();
        ScratchFrame<Variable> made_here(context.scratch);
        for (Declaration d : context.scope().members_after(none_value))
            if (auto instance = d.as_variable();
                instance && instance->binding())
                made_here.append(*instance);
        rename_bindings(bound, made_here);
    }
    auto body = substatement(pattern.body(), ScopeEntry::Free);
    if (!body)
        return body.failure();
    return loop.statement(at, none_value, **body);
}

/* [stmt.dcl]: the pattern's variables declared again, of their
   substituted types, with their substituted initializers */
/* `e` is the variable of a structured binding declaration: its bindings
   follow it */
bool Substitution::is_bound(Statement pattern, Variable e) const
{
    bool after = false;
    for (Variable variable : pattern.variables()) {
        if (after)
            return static_cast<bool>(variable.binding());
        after = variable == e;
    }
    return false;
}

/* [dcl.struct.bind]: the declaration of `e` and its bindings instantiated */
Checked Substitution::bind(Statement pattern, Variable e)
{
    auto declared = type(e.declared_type());
    if (!declared)
        return declared.failure();
    auto initial = expression(*e.initializer());
    if (!initial)
        return initial.failure();
    ScratchFrame<BoundName> names(context.scratch);
    bool awaited = (*e.initializer()).is_type_dependent();
    bool after = false;
    for (Variable variable : pattern.variables()) {
        if (after && !variable.binding())
            break;
        if (after)
            names.append({.name = variable.name(),
                          .where = variable.where(),
                          .pack = names_pack(variable),
                          .maybe_unused = variable.is_referenced() || !awaited,
                          .advice = variable.use_advice()});
        after = after || variable == e;
    }
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    if (Checked bound = StructuredBindingRules(context).bind(
            e.where(), **declared, *initial,
            {.duration = e.storage_duration(),
             .constexpr_ = false,
             .internal = false,
             .defined = true},
            names);
        !bound)
        return bound.failure();
    /* (the pattern's binding of each new one, by its name) */
    after = false;
    ScratchFrame<Variable> bound(context.scratch);
    for (Variable variable : pattern.variables()) {
        if (after && !variable.binding())
            break;
        if (after)
            bound.append(variable);
        after = after || variable == e;
    }
    ScratchFrame<Variable> bound_here(context.scratch);
    for (Declaration d : block.members_after(before))
        if (auto variable = d.as_variable(); variable && variable->binding())
            bound_here.append(*variable);
    rename_bindings(bound, bound_here);
    return done;
}

/* the pattern's bindings `from` are the instance's `to`, a pack the ones the
   others leave ([ext:clang_structured_binding_packs]) */
void Substitution::rename_bindings(const ScratchFrame<Variable> &from,
                                   const ScratchFrame<Variable> &to)
{
    uint32_t next = 0;
    for (Variable variable : from) {
        if (!names_pack(variable)) {
            rename(variable, to[next++]);
            continue;
        }
        rename_pack(variable);
        for (uint32_t i = to.size() + 1 - from.size(); i > 0; i--)
            pack_element(to[next++]);
    }
}

/* [dcl.constexpr]/10, [dcl.constinit]/2: a local variable's initializer,
   checked once the arguments are known */
Checked Substitution::initialized(Variable instance, Expression value)
{
    Location at = instance.where();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (Checked checked = initialization.check_constexpr(at, instance, value);
        !checked)
        return checked;
    if (Checked checked = initialization.check_constinit(at, instance, value);
        !checked)
        return checked;
    context.initialize_variable(instance, value);
    return done;
}

/* -Wunused-variable: a template's definition says what no argument changes,
   and the attributes of its variable are the instance's */
void Substitution::named_as(Variable pattern, Variable instance)
{
    if (pattern.is_referenced() || !pattern.type().is_dependent() ||
        pattern.use_advice().maybe_unused ||
        pattern.symbol_attributes().cleanup)
        context.reference(instance);
}

Variable Substitution::declared_instance(Variable pattern, Type type)
{
    Variable instance =
        context.declare_variable(pattern.where(), pattern.name(), type,
                                 {.duration = pattern.storage_duration(),
                                  .constexpr_ = pattern.is_constexpr(),
                                  .internal = false,
                                  .defined = true,
                                  .constinit_ = pattern.is_constinit(),
                                  .thread_ = pattern.thread_storage()});
    if (pattern.keeps_temporaries())
        context.keep_temporaries(instance);
    context.local_declared(instance);
    /* [class.union.anon]/1: the instance's class is anonymous too */
    auto union_ = pattern.type().as_class();
    auto made = type.as_class();
    if (union_ && made && !made->anonymous_object() &&
        union_->anonymous_object() == Optional<Declaration>(pattern))
        made->become_anonymous(context, instance);
    rename(pattern, instance);
    named_as(pattern, instance);
    record_local(pattern, instance);
    return instance;
}

Checked Substitution::destroyed(Variable instance)
{
    if (auto c = instance.type().element_type().as_class())
        return AccessRules(context).destructor_accessible(
            instance.where(), *c, AccessRules::Destroyed::Variable);
    return done;
}

/* [temp.inst]/1: the block-scope declaration of the function `pattern`,
   whose type depends on a template parameter: the specialization's */
Checked Substitution::block_function(Function pattern)
{
    /* (declared again in the same block: the pattern's default arguments are
       those of both declarations) */
    for (const Binding &made : bindings)
        if (made.from == Declaration(pattern))
            return done;
    Location at = pattern.where();
    auto returns = type(pattern.declared_return_type());
    if (!returns)
        return returns.failure();
    Optional<FunctionParameters> made;
    if (*returns) {
        auto substituted = parameters(pattern);
        if (!substituted)
            return substituted.failure();
        made = *substituted;
    }
    /* (each default argument with the declaration: its scope is the body) */
    uint32_t i = 0;
    if (made)
        for (Parameter parameter : context.parameter_list(*made)) {
            uint32_t of = i++;
            if (!parameter.default_argument)
                continue;
            auto value = initializer(*parameter.default_argument);
            if (!value)
                return value.failure();
            context.set_default_argument(*made, of, *value);
        }
    if (!made)
        return invalid_type(context, at, "temp.inst",
                            "a function's type invalid with the "
                            "template's arguments");
    DeclarationRules declarations(context);
    auto function = FunctionRules(declarations)
                        .instantiated_block_function(pattern, **returns, *made);
    if (!function)
        return function.failure();
    rename(pattern, *function);
    if (auto body = context.scope().function())
        context.record_local_instance(pattern, *function, *body);
    return done;
}

/* ... of the variable `pattern` */
Checked Substitution::block_variable(Variable pattern)
{
    for (const Binding &made : bindings)
        if (made.from == Declaration(pattern))
            return done;
    auto made = type(pattern.type());
    if (!made)
        return made.failure();
    if (!*made)
        return invalid_type(context, pattern.where(), "temp.inst",
                            "a variable's type invalid with the template's "
                            "arguments");
    DeclarationRules declarations(context);
    auto variable = VariableRules(declarations)
                        .instantiated_block_variable(pattern, **made);
    if (!variable)
        return variable.failure();
    rename(pattern, *variable);
    return done;
}

Analysed<Statement> Substitution::declaration_statement(Statement pattern)
{
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    /* [class.local]: a class or enumeration no variable is of too */
    auto declared_here = pattern.declared_type();
    if (declared_here && declared_here->as_function()) {
        if (Checked made = block_function(*declared_here->as_function()); !made)
            return made.failure();
    } else if (declared_here && declared_here->as_variable()) {
        if (Checked made = block_variable(*declared_here->as_variable()); !made)
            return made.failure();
    } else if (auto declared = declared_here) {
        Type named = Type::placeholder();
        if (auto enumeration = declared->as_enumeration())
            named = Type::of_enumeration(*enumeration);
        else
            named = Type::of_class(*declared);
        if (auto made = type(named); !made)
            return made.failure();
    }
    Failures not_initialized;
    for (Variable variable : pattern.variables()) {
        /* [dcl.struct.bind]: made with the variable they are of */
        if (variable.binding())
            continue;
        Restore<Location> declared_at(point, variable.where());
        if (is_bound(pattern, variable)) {
            if (Checked bound = bind(pattern, variable); !bound)
                return bound.failure();
            continue;
        }
        if (variable.declared_type().has_placeholder()) {
            auto found = deduced(variable);
            if (!found)
                return found.failure();
            Variable instance = declared_instance(variable, found->type);
            if (Checked aligned = TemplateRules(context).instantiate_alignment(
                    *this, variable, instance, found->type);
                !aligned)
                return aligned.failure();
            if (Checked carried = CleanupRules(context).cleanup_instantiated(
                    variable, instance);
                !carried)
                return carried.failure();
            if (Checked made = initialized(instance, found->initializer); !made)
                return made.failure();
            if (Checked checked = destroyed(instance); !checked)
                return checked.failure();
            DeclarationRules declarations(context);
            if (Checked kept =
                    VariableRules(declarations).deduced_alias(instance);
                !kept)
                return kept.failure();
            continue;
        }
        AliasAlignment named;
        auto declared_substituted = type_keeping(variable.type(), named);
        if (!declared_substituted)
            return declared_substituted.failure();
        Optional<Type> declared = *declared_substituted;
        if (!declared)
            return invalid_type(context, variable.where(), "temp.inst",
                                "a type invalid with the template's "
                                "arguments");
        if (Checked made = TemplateRules(context).complete(*declared); !made)
            return made.failure();
        /* [basic.def]/5 */
        if (declared->is_void() ||
            (declared->as_class() && !declared->is_dependent() &&
             !declared->is_complete()))
            return incomplete_variable_type(context, variable.where(),
                                            *declared);
        Variable instance = declared_instance(variable, *declared);
        if (instance.type().is_variably_sized() &&
            !variable.type().is_variably_sized()) {
            if (instance.storage_duration() != StorageDuration::Automatic ||
                instance.is_constexpr())
                return context.ill_formed(
                    instance.where(), "ext:clang_vla",
                    "variable length array declaration cannot have 'static' "
                    "storage duration");
            if (variable.initializer())
                return context.ill_formed(instance.where(), "ext:clang_vla",
                                          "variable-sized object may not be "
                                          "initialized");
        }
        if (auto written = context.written_bounds(variable)) {
            auto bounds = expression(*written);
            if (!bounds)
                return bounds.failure();
            context.set_written_bounds(instance, *bounds);
        }
        if (Checked aligned = TemplateRules(context).instantiate_alignment(
                *this, variable, instance, *declared);
            !aligned)
            return aligned.failure();
        if (Checked kept = TemplateRules(context).substituted_alias(
                instance, *declared, named);
            !kept)
            return kept.failure();
        if (Checked carried =
                CleanupRules(context).cleanup_instantiated(variable, instance);
            !carried)
            return carried.failure();
        if (Checked checked = destroyed(instance); !checked)
            return checked.failure();
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .place = variable.where(),
                      .declared = true});
        if (auto initializer = variable.initializer()) {
            auto value = expression(*initializer);
            if (value.diagnosed())
                initialization.check_omitted_elements(instance,
                                                      instance.where());
            /* (the variable is declared all the same: what names it is
               analysed; a constexpr one's value is asked for) */
            if (!value && !instance.is_constexpr()) {
                not_initialized.add(value.failure());
                continue;
            }
            if (!value)
                return value.failure();
            /* [dcl.init.aggr]/6: an array of unknown bound has as many
               elements as its initializer */
            if (auto array = declared->as_array();
                array && !array->has_bound() && value->type().as_array())
                context.complete_variable_type(instance, value->type());
            Checked made = initialized(instance, *value);
            if (!made && !instance.is_constexpr())
                not_initialized.add(made.failure());
            else if (!made)
                return made.failure();
        } else if (variable.type().is_instantiation_dependent() ||
                   !(*declared == variable.type())) {
            /* [dcl.init]/7: default-initialized by its class's default
               constructor, chosen now */
            auto constructed = initialization.default_initialize(
                SyntaxElement(), variable.where(), *declared);
            if (!constructed)
                return constructed.failure();
            Optional<Expression> value = *constructed;
            if (!value && instance.is_constexpr())
                value = Expression(new (context) ValueInitialized(
                    variable.where(), *declared));
            if (value) {
                if (Checked checked = initialization.check_constexpr(
                        variable.where(), instance, *value);
                    !checked)
                    return checked.failure();
                context.initialize_variable(instance, *value);
            }
        } else if (auto c = declared->element_type().as_class()) {
            /* (chosen in the template, which made no object) */
            context.mark_default_constructor_used(*c, variable.where());
        }
    }
    if (not_initialized) {
        only_initializers = true;
        return not_initialized.failed();
    }
    ScratchFrame<Variable> made(context.scratch);
    for (Declaration d : block.members_after(before))
        if (auto variable = d.as_variable()) {
            made.append(*variable);
            StatementRules(context).instantiated_in_lambda(*variable);
        }
    return new (context) DeclarationNode(pattern.where(), made);
}

} // namespace cplusplus::sema

} // extern "C++"
