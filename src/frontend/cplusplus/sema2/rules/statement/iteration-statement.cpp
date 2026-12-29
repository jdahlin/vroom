/*
 * iteration-statement.cpp: [stmt.iter] Iteration statements, and the
 * statements that only they and [stmt.switch] give a meaning: break,
 * continue and the case labels.
 *
 *     iteration-statement:
 *         while ( condition ) statement
 *         do statement while ( expression ) ;
 *         for ( init-statement condition_opt ; expression_opt ) statement
 *         for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 */
#include "../template/unexpanded-packs.h"
#include "../overload/user-conversion.h"
#include "../../context/statement-nodes.h"
#include "range-for.h"
#include "../declaration/coroutine-definition.h"
#include "statements.h"

#include <algorithm>
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../declaration/attributes.h"
#include "../declaration/declarations.h"
#include "../conversion/standard-conversions.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../declaration/structured-binding.h"
#include "../declaration/variables.h"

namespace cplusplus::sema2
{

/* [stmt.pre]/6: "The value of a condition that is an expression is the
   value of the expression, contextually converted to bool for statements
   other than switch; if that conversion is ill-formed, the program is
   ill-formed." */
Analysed<Expression> StatementRules::bool_condition(SyntaxElement written)
{
    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto condition = expressions.expression(written);
    if (!condition)
        return condition.failure();
    if (Checked checked =
            expanded(context, *condition, condition->where(), "expression");
        !checked)
        return checked.failure();
    auto converted = expressions.contextually_converted(written, *condition);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return expressions.not_contextually_bool(condition->where(),
                                                 *condition);
    if (context.binary_count() != binaries)
        InitializationRules(context).check_full_expression(**converted);
    return **converted;
}

/* [stmt.pre]/4: "A condition that is not an expression is a declaration":
   the variable it declares and its declaration-statement */
Analysed<StatementRules::ConditionVariable>
StatementRules::condition_variable(SyntaxElement written)
{
    DeclarationRules declarations(context);
    auto variable = VariableRules(declarations)
                        .condition_variable(ConditionDeclaration(written));
    if (!variable)
        return variable.failure();
    context.reference(*variable);
    ScratchFrame<Variable> declared(context.scratch);
    declared.append(*variable);
    return ConditionVariable{
        .declaration =
            new (context) DeclarationNode(context.location(written), declared),
        .named = new (context) VariableName((*variable).where(), *variable)};
}

/* /6: "The value of a condition that is an initialized declaration in a
   statement other than a switch statement is the value of the declared
   variable contextually converted to bool" */
Analysed<StatementRules::Condition>
StatementRules::condition(SyntaxElement written)
{
    if (!written.is(SyntaxKind::Condition)) {
        auto value = bool_condition(written);
        if (!value)
            return value.failure();
        return Condition{.declaration = none_value, .value = *value};
    }
    auto declared = condition_variable(written);
    if (!declared)
        return declared.failure();
    ExpressionRules expressions(context);
    auto converted = expressions.contextually_converted(
        (*declared).named.where(), (*declared).named);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return expressions.not_contextually_bool(context.location(written),
                                                 (*declared).named);
    return Condition{.declaration = (*declared).declaration,
                     .value = **converted};
}

/* [stmt.if]/3, [stmt.switch]/7, [stmt.for]/1: "{ init-statement
   statement }", of the declarative region the caller entered */
Statement StatementRules::after(Location at, Optional<Statement> init,
                                Statement statement)
{
    if (!init)
        return statement;
    ScratchFrame<Statement> both(context.scratch);
    both.append(*init);
    both.append(statement);
    return new (context) CompoundNode(at, both);
}

/* [stmt.iter]/2: "The substatement in an iteration-statement implicitly
   defines a block scope"; break and continue in it are the loop's */
Analysed<Statement> StatementRules::loop_body(SyntaxElement written,
                                              BlockNumber number)
{
    Context::Nesting inner = context.nesting;
    inner.loops++;
    inner.breakable++;
    Restore<Context::Nesting> nesting(context.nesting, inner);
    auto body = substatement(written, ScopeEntry::Free, number);
    if (!body)
        return body.failure();
    if (Checked checked = fallthrough_not_last(*body); !checked)
        return checked.failure();
    return *body;
}

namespace
{

/* records the names of a structured binding as refused */
struct RefusedBindings {
    Context &context;
    void ellipsis(SyntaxElement)
    {
    }
    void append(SyntaxElement identifier)
    {
        context.declarator_refused(identifier);
    }
};

} // namespace

/* a loop whose condition failed: the body all the same, the condition's
   name refused */
Failed StatementRules::without_condition(SyntaxElement condition,
                                         SyntaxElement body, Failed failed)
{
    if (condition && condition.is(SyntaxKind::Condition))
        context.declarator_refused(
            ConditionDeclaration(condition).declarator());
    return worse(failed, loop_body(body));
}

/* ... and a range-for whose head failed */
Failed StatementRules::without_range(ForRangeDeclaration declaration,
                                     SyntaxElement body, Failed failed)
{
    SyntaxElement declared = declaration.identifier();
    if (cplusplus::Declarator d = declaration.declarator())
        declared = d;
    context.declarator_refused(declared);
    RefusedBindings bindings{context};
    (void)syntax::structured_binding_parts(declaration, &bindings);
    return worse(failed, loop_body(body));
}

/* [stmt.while]/1: "the substatement is executed repeatedly until the value
   of the condition ([stmt.select]) becomes false.  The test takes place
   before each execution of the substatement."  [stmt.do]/1: "The
   expression is contextually converted to bool"; /2: "the substatement
   is executed repeatedly until the value of the expression becomes
   false.  The test takes place after each execution of the statement."
   [stmt.for]/1: the init-statement, then while the condition holds the
   statement and the expression, each a discarded-value expression */
Analysed<Statement>
StatementRules::iteration_statement(IterationStatement written)
{
    syntax::IterationParts parts = syntax::iteration_parts(written);
    Location at = context.location(written);
    if (parts.range)
        return range_for_statement(written, parts);
    if (parts.keyword == StandardKeyword::Do) {
        /* (its own scope, empty: the body's is not the enclosing
           block's outermost, [basic.scope.block]/3) */
        BlockScope block(context, BlockNumber::Enclosing);
        auto body = loop_body(parts.body);
        if (!body)
            return worse(body.failure(), bool_condition(parts.condition));
        auto condition = bool_condition(parts.condition);
        if (!condition)
            return condition.failure();
        return new (context) LoopNode(StatementKind::Do, at, none_value,
                                      *condition, none_value, *body);
    }
    if (parts.keyword == StandardKeyword::While) {
        BlockScope block(context);
        auto tested = condition(parts.condition);
        if (!tested)
            return without_condition(parts.condition, parts.body,
                                     tested.failure());
        auto body = loop_body(parts.body);
        if (!body)
            return body.failure();
        if (auto declared = (*tested).declaration)
            return new (context)
                ConditionLoopNode(StatementKind::While, at, *declared,
                                  (*tested).value, none_value, *body);
        return new (context) LoopNode(StatementKind::While, at, none_value,
                                      (*tested).value, none_value, *body);
    }
    /* [stmt.for]/1: the init-statement's names are in scope to the end of
       the statement */
    BlockScope block(context);
    Failures failed;
    auto init = statement(syntax::Statement(parts.init));
    if (!init)
        failed.add(init);
    Optional<Expression> tested;
    Optional<Statement> declared;
    if (parts.condition) {
        auto analysed = condition(parts.condition);
        if (analysed) {
            tested = (*analysed).value;
            declared = (*analysed).declaration;
        } else {
            if (parts.condition.is(SyntaxKind::Condition))
                context.declarator_refused(
                    ConditionDeclaration(parts.condition).declarator());
            failed.add(analysed);
        }
    }
    Optional<Expression> increment;
    if (parts.increment) {
        ExpressionRules expressions(context);
        auto analysed = expressions.expression(parts.increment);
        if (analysed) {
            /* [stmt.for]/1: as an expression-statement's */
            auto discarded = expressions.discarded(*analysed);
            failed.add(discarded);
            unused_result(*analysed);
            if (discarded)
                increment = *discarded;
            failed.add(
                expanded(context, *analysed, analysed->where(), "expression"));
        } else if (analysed.unsupported() || context.is_trapping() ||
                   syntax::ends_with_arguments(parts.increment)) {
            /* ([impl.clang]: the loop goes without one in error, but a
               call's) */
            failed.add(analysed);
        }
    }
    auto body = loop_body(parts.body, BlockNumber::Enclosing);
    if (failed) {
        failed.add(body);
        return failed.failed();
    }
    if (!body)
        return body.failure();
    /* (its variable made by each iteration, the init-statement's once) */
    if (declared)
        return after(at, *init,
                     new (context)
                         ConditionLoopNode(StatementKind::For, at, *declared,
                                           *tested, increment, *body));
    return new (context)
        LoopNode(StatementKind::For, at, *init, tested, increment, *body);
}

/* [stmt.ranged]: in its own scope the init-statement's names and the
   variables range, begin and end; in the loop's body's the
   for-range-declaration's */
Analysed<Statement>
StatementRules::range_for_statement(IterationStatement written,
                                    const syntax::IterationParts &parts)
{
    Location at = context.location(written);
    BlockScope block(context);
    Optional<Statement> init;
    ForRangeDeclaration declaration(parts.range_declaration);
    if (parts.awaits) {
        context.warning(context.location(parts.awaits), "deprecated-coroutine",
                        "'for co_await' belongs to CoroutineTS instead of "
                        "C++20, which is deprecated");
        if (Checked started = CoroutineRules(context, parts.awaits).awaiting();
            !started)
            return without_range(declaration, parts.body, started.failure());
    }
    if (parts.init) {
        auto analysed = statement(syntax::Statement(parts.init));
        if (!analysed)
            return without_range(declaration, parts.body, analysed.failure());
        init = *analysed;
    }
    DeclarationRules declarations(context);
    if (syntax::structured_binding(declaration))
        return bound_range_for(at, init, declaration, parts);
    auto declared = declarations.range_declaration(declaration);
    auto range = InitializationRules(context).clause(parts.range_initializer);
    if (!declared)
        return without_range(declaration, parts.body,
                             worse(declared.failure(), range));
    if (!range)
        return without_range(declaration, parts.body, range.failure());
    if (Checked checked =
            expanded(context, *range, range->where(), "expression");
        !checked)
        return without_range(declaration, parts.body, checked.failure());
    RangeForRules loop(context, range->where(),
                       static_cast<bool>(parts.awaits));
    auto waits = loop.ends_wait(*range);
    if (!waits)
        return without_range(declaration, parts.body, waits.failure());
    const RangeDeclaration &d = *declared;
    NamedDeclaration variable{.at = context.location(d.id),
                              .id = d.id,
                              .name = context.name(d.id),
                              .type = d.type,
                              .placeholder = d.placeholder,
                              .constexpr_ = d.constexpr_,
                              .maybe_unused = d.maybe_unused};
    /* [temp.res]/8: what it is equivalent to waits for the range's type */
    if (*waits) {
        BlockScope iteration(context, BlockNumber::Enclosing);
        auto unknown =
            VariableRules(declarations)
                .initialized_variable(variable,
                                      new (context) DeclaredValue(
                                          variable.at, context.dependent_type(),
                                          ValueCategory::Lvalue));
        if (!unknown)
            return unknown.failure();
        auto body = loop_body(parts.body, BlockNumber::Enclosing);
        if (!body)
            return body.failure();
        return after(at, init,
                     new (context) RangeForNode(
                         at, *range, *unknown,
                         new (context) DeclaredValue(variable.at, d.type,
                                                     ValueCategory::Lvalue),
                         *body, static_cast<bool>(parts.awaits)));
    }
    if (Checked begun = loop.begin(*range); !begun)
        return without_range(declaration, parts.body, begun.failure());
    BlockScope iteration(context, BlockNumber::Enclosing);
    auto element = loop.element(variable);
    if (!element)
        return without_range(declaration, parts.body, element.failure());
    auto body = loop_body(parts.body, BlockNumber::Enclosing);
    if (!body)
        return body.failure();
    return loop.statement(at, init, *body);
}

/* ... whose for-range-declaration is a structured binding declaration
   ([dcl.struct.bind]) */
Analysed<Statement>
StatementRules::bound_range_for(Location at, Optional<Statement> init,
                                ForRangeDeclaration declaration,
                                const syntax::IterationParts &parts)
{
    DeclarationRules declarations(context);
    ScratchFrame<BoundName> names(context.scratch);
    auto type = declarations.range_bindings(declaration, &names);
    auto range = InitializationRules(context).clause(parts.range_initializer);
    if (!type)
        return without_range(declaration, parts.body,
                             worse(type.failure(), range));
    if (!range)
        return without_range(declaration, parts.body, range.failure());
    if (Checked checked =
            expanded(context, *range, range->where(), "expression");
        !checked)
        return without_range(declaration, parts.body, checked.failure());
    RangeForRules loop(context, range->where(),
                       static_cast<bool>(parts.awaits));
    auto waits = loop.ends_wait(*range);
    if (!waits)
        return without_range(declaration, parts.body, waits.failure());
    Location place =
        context.location(syntax::structured_binding_bracket(declaration));
    /* [temp.res]/8: what it is equivalent to waits for the range's type */
    if (*waits) {
        BlockScope iteration(context, BlockNumber::Enclosing);
        if (Checked bound = StructuredBindingRules(context).bind(
                place, *type,
                new (context) DeclaredValue(place, context.dependent_type(),
                                            ValueCategory::Lvalue),
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true},
                names);
            !bound)
            return bound.failure();
        Optional<Variable> held;
        for (Declaration member : context.scope().members_after(none_value))
            if (!held)
                held = member.as_variable();
        auto body = loop_body(parts.body, BlockNumber::Enclosing);
        if (!body)
            return body.failure();
        return after(at, init,
                     new (context)
                         RangeForNode(at, *range, *held,
                                      new (context) DeclaredValue(
                                          place, *type, ValueCategory::Lvalue),
                                      *body, static_cast<bool>(parts.awaits)));
    }
    if (Checked begun = loop.begin(*range); !begun)
        return without_range(declaration, parts.body, begun.failure());
    BlockScope iteration(context, BlockNumber::Enclosing);
    if (Checked bound = loop.bindings(place, *type, names); !bound)
        return without_range(declaration, parts.body, bound.failure());
    auto body = loop_body(parts.body, BlockNumber::Enclosing);
    if (!body)
        return body.failure();
    return loop.statement(at, init, *body);
}

/* [stmt.switch]/2: "The condition shall be of integral type, enumeration
   type, or class type. ... If the (possibly converted) type is subject to
   integral promotions ([conv.prom]), the condition is converted to the
   promoted type."  `condition` as that, of the switch at `at` */
Analysed<Expression> StatementRules::switch_condition(Location at,
                                                      Expression condition)
{
    if (condition.is_type_dependent())
        return condition;
    /* "If of class type, the condition is contextually implicitly converted
       ([conv]) to an integral or enumeration type." */
    if (condition.type().as_class()) {
        auto found = UserConversionRules(context, false).to_integral(condition);
        if (!found)
            return found.failure();
        if (found->several)
            return context.ill_formed(condition.where(), "conv",
                                      "multiple conversions from switch "
                                      "condition type '{}' to an integral or "
                                      "enumeration type",
                                      condition.type());
        if (found->explicit_)
            return context.ill_formed(condition.where(), "conv",
                                      "switch condition type '{}' requires "
                                      "explicit conversion to '{}'",
                                      condition.type(), *found->explicit_);
        if (found->value)
            condition = *found->value;
    }
    auto value = InitializationRules(context).pointer_value(condition);
    if (!value)
        return value.failure();
    Type type = value->type().unqualified();
    if (!type.is_integral() && !type.is_enumeration())
        return context.ill_formed(at, "stmt.switch",
                                  "statement requires expression of "
                                  "integer type ('{}' invalid)",
                                  condition.type());
    if (type.is_scoped_enumeration())
        return *value;
    ConversionRules conversions(context);
    Expression promoted = conversions.promote_enumeration(*value);
    return conversions.integral(promoted, conversions.promoted(promoted));
}

/* the nesting of the body of a switch on `type`, entered from here */
Context::Nesting StatementRules::switch_nesting(Type type)
{
    Context::Nesting inner = context.nesting;
    inner.breakable++;
    inner.switch_type = type;
    inner.switch_outer = context.scope();
    return inner;
}

/* [stmt.switch]/5: "When the switch statement is executed, its condition is
   evaluated.  If one of the case constants has the same value as the
   condition, control is passed to the statement following the matched case
   label.  If no case constant matches the condition, and if there is a
   default label, control passes to the statement labeled by the default
   label." */
Analysed<Statement>
StatementRules::switch_statement(SelectionStatement written,
                                 syntax::SelectionParts parts)
{
    BlockScope block(context);
    Location at = context.location(written);
    Optional<Statement> init;
    Failures failed;
    if (parts.init) {
        auto analysed = statement(syntax::Statement(parts.init));
        if (analysed)
            init = *analysed;
        else
            failed.add(analysed);
    }
    Optional<Statement> declared;
    Optional<Expression> given;
    if (parts.condition.is(SyntaxKind::Condition)) {
        auto variable = condition_variable(parts.condition);
        if (variable) {
            declared = (*variable).declaration;
            given = (*variable).named;
        } else {
            context.declarator_refused(
                ConditionDeclaration(parts.condition).declarator());
            failed.add(variable);
        }
    } else {
        auto analysed = ExpressionRules(context).expression(parts.condition);
        Checked checked = done;
        if (analysed)
            checked =
                expanded(context, *analysed, analysed->where(), "expression");
        if (analysed && checked)
            given = *analysed;
        else if (analysed)
            failed.add(checked);
        else
            failed.add(analysed);
    }
    Analysed<Expression> promoted = Failed{Failure::Diagnosed};
    if (given) {
        promoted = switch_condition(at, *given);
        failed.add(promoted);
    }
    if (failed) {
        /* (the body all the same: its labels of an unknown type are kept
           unchecked) */
        Restore<Context::Nesting> nesting(
            context.nesting, switch_nesting(context.dependent_type()));
        failed.add(
            substatement(parts.then, ScopeEntry::Free, BlockNumber::Enclosing));
        return failed.failed();
    }
    Type type = promoted->type().unqualified();
    Restore<Context::Nesting> nesting(context.nesting, switch_nesting(type));
    uint32_t ill_formed = context.ill_formed_cases;
    auto body =
        substatement(parts.then, ScopeEntry::Free, BlockNumber::Enclosing);
    if (!body)
        return body.failure();
    if (Checked distinct = distinct_cases(*body, type); !distinct)
        return distinct.failure();
    if (context.ill_formed_cases != ill_formed)
        return Failed{Failure::Diagnosed};
    if (body->kind() == StatementKind::Compound)
        if (Checked checked = fallthrough_precedes_label(*body, true); !checked)
            return checked.failure();
    /* (the condition's variable as the init-statement's: made once) */
    Optional<Statement> before = declared;
    Optional<Statement> outer = init;
    if (!declared) {
        before = init;
        outer = none_value;
    }
    return after(at, outer,
                 new (context) LoopNode(StatementKind::Switch, at, before,
                                        *promoted, none_value, *body));
}

namespace
{

/* a case label's values, sorted: a signed one with its sign bit flipped,
   compared as unsigned; one of more than 128 bits as how many of the labels'
   are less */
struct CaseValues {
    common::UInt128 key, last;
    uint32_t order;
    ConstantValue value;
};

/* (of one value, in clang's order: by value, then as written) */
bool by_value(const CaseValues &x, const CaseValues &y)
{
    return x.key < y.key || (x.key == y.key && x.order < y.order);
}

} // namespace

/* clang's order and places: of single values equal ones, each with the one
   before it; then each GNU case range that holds a single
   value or meets the range before it, at the range */
Checked StatementRules::distinct_values(const ScratchFrame<Statement> &labels,
                                        Type type)
{
    bool is_signed = true;
    if (type.is_integral())
        is_signed = context.is_signed(type.representation());
    common::UInt128 flip = 0;
    if (is_signed)
        flip = common::UInt128{1} << 127;
    FundamentalType which = type.representation();
    auto less = [&](ConstantValue x, ConstantValue y) {
        return context.binary_value(BinaryOperator::Less, x, which, y, which)
            .value.low;
    };
    auto key = [&](ConstantValue value) {
        common::UInt128 rank = 0;
        if (is_big_integer(which)) {
            for (Statement label : labels) {
                if (auto other = label.case_value())
                    rank += less(*other, value);
                if (auto other = label.case_last())
                    rank += less(*other, value);
            }
            return rank;
        }
        return static_cast<common::UInt128>(context.integer_of(value, which)) ^
               flip;
    };
    OwnedArray<CaseValues> singles, ranges;
    for (uint32_t i = 0; i < labels.size(); i++) {
        /* (a dependent one is compared in each instantiation) */
        auto value = labels[i].case_value();
        if (!value)
            continue;
        auto last = labels[i].case_last();
        if (last)
            ranges.append({.key = key(*value),
                           .last = key(*last),
                           .order = i,
                           .value = *last});
        else
            singles.append({.key = key(*value),
                            .last = key(*value),
                            .order = i,
                            .value = *value});
    }
    std::sort(singles.begin(), singles.end(), by_value);
    std::sort(ranges.begin(), ranges.end(), by_value);
    Optional<Failed> failed;
    auto duplicate = [&](uint32_t at, const CaseValues &previous) {
        failed = context.ill_formed(
            labels[at].where(), "stmt.switch", "duplicate case value '{}'",
            context.shown_integer(previous.value, which));
        context.note(labels[previous.order].where(),
                     "previous case defined here");
    };
    for (uint32_t i = 1; i < singles.size(); i++)
        if (singles[i].key == singles[i - 1].key)
            duplicate(singles[i].order, singles[i - 1]);
    Optional<CaseValues> before;
    uint32_t first = 0;
    for (const CaseValues &range : ranges) {
        if (range.key > range.last) {
            context.warning(labels[range.order].where(), "",
                            "empty case range specified");
            continue;
        }
        while (first < singles.size() && singles[first].key < range.key)
            first++;
        /* (the largest single value it holds) */
        uint32_t end = first;
        while (end < singles.size() && singles[end].key <= range.last)
            end++;
        Optional<CaseValues> held;
        if (end > first)
            held = singles[end - 1];
        if (before && range.key <= before->last)
            held = *before;
        if (held)
            duplicate(range.order, *held);
        before = range;
    }
    if (failed)
        return *failed;
    return done;
}

/* [stmt.switch]/2: "No two of the case constants in the same switch shall
   have the same value after conversion."  /3: "There shall be at most one
   label of the form default : within a switch statement." */
Checked StatementRules::distinct_cases(Statement body, Type type)
{
    struct Collect {
        ScratchFrame<Statement> &labels;
        void operator()(Statement label)
        {
            labels.append(label);
        }
    };
    ScratchFrame<Statement> labels(context.scratch);
    Collect collect{.labels = labels};
    each_case(body, collect);
    Optional<Failed> failed;
    /* clang's order: the default labels as they come, then the values */
    Optional<Statement> first_default;
    for (Statement label : labels) {
        if (!label.is_default())
            continue;
        if (!first_default) {
            first_default = label;
            continue;
        }
        failed = context.ill_formed(label.where(), "stmt.switch",
                                    "multiple default labels in one switch");
        context.note(first_default->where(), "previous case defined here");
    }
    if (Checked values = distinct_values(labels, type); !values)
        failed = values.failure();
    if (failed)
        return *failed;
    return done;
}

Analysed<Expression> StatementRules::case_label_value(SyntaxElement written,
                                                      Type type)
{
    auto analysed = ExpressionRules(context).expression(written);
    if (!analysed)
        return analysed.failure();
    if (Checked checked =
            expanded(context, *analysed, analysed->where(), "case value");
        !checked)
        return checked.failure();
    return case_constant(*analysed, type, context.location(written));
}

/* [stmt.switch]/2: `written`, a case's constant-expression, as "a converted
   constant expression of the adjusted type of the switch condition",
   `type`: a Literal of that type; a dependent one as it is, for the
   instantiation */
Analysed<Expression> StatementRules::case_constant(Expression written,
                                                   Type type,
                                                   Optional<Location> place)
{
    if (type.is_dependent() || written.is_value_dependent())
        return written;
    Location at = place.value_or(written.where());
    InitializationRules initialization(context);
    if (written.type().as_class()) {
        auto called = initialization.conversion_result(type, written);
        if (!called)
            return called.failure();
        written = *called;
    }
    auto prvalue = initialization.pointer_value(written);
    if (!prvalue)
        return prvalue.failure();
    Type from = prvalue->type().unqualified();
    if (type.is_scoped_enumeration() || from.is_scoped_enumeration()) {
        if (!(from == type))
            return context.ill_formed(at, "expr.const",
                                      "value of type '{}' is not implicitly "
                                      "convertible to '{}'",
                                      from, type);
    } else if (!from.is_integral() && !from.is_enumeration()) {
        return context.ill_formed(at, "expr.const",
                                  "expression is not an integral "
                                  "constant expression");
    }
    if (Checked checked = case_fits(at, *prvalue, type); !checked)
        return checked.failure();
    Expression converted = *prvalue;
    if (!(from == type)) {
        auto arithmetic = ConversionRules(context).arithmetic(*prvalue, type);
        if (!arithmetic)
            return arithmetic.failure();
        if (*arithmetic)
            converted = **arithmetic;
    }
    ConstantExpressionRules(context).constant_evaluated(converted);
    auto constant = initialization.constant_value(converted);
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(at, "expr.const",
                                  "expression is not an integral "
                                  "constant expression");
    return new (context)
        LiteralExpression(at, type, **constant, LiteralCategory::Integer);
}

/* [stmt.label]/2: "Case labels and default labels shall occur only in
   switch statements."  [stmt.switch]/4: "a case or default label is
   associated with the smallest switch enclosing it" */
Analysed<Statement> StatementRules::labeled_statement(LabeledStatement written)
{
    syntax::LabelKind label = syntax::label_kind(written);
    if (label.keyword == StandardKeyword::Goto)
        return identifier_label(written, label);
    if (label.attributes)
        if (Checked checked = attributes(context, label.attributes,
                                         AttributeSubject::Statement);
            !checked)
            return checked.failure();
    Optional<Type> switch_type = context.nesting.switch_type;
    if (!switch_type) {
        if (label.keyword == StandardKeyword::Case)
            return context.ill_formed(written, "stmt.label",
                                      "'case' statement not in switch "
                                      "statement");
        return context.ill_formed(written, "stmt.label",
                                  "'default' statement not in switch "
                                  "statement");
    }
    Checked reached = jump_into_scope(context.location(written));
    Optional<Expression> value;
    Optional<Expression> last;
    bool ill_formed = false;
    if (label.keyword == StandardKeyword::Case) {
        auto constant = case_label_value(label.value, *switch_type);
        if (constant)
            value = *constant;
        else if (constant.failure().why == Failure::Diagnosed)
            ill_formed = true;
        else
            return constant.failure();
    }
    /* [ext.gnu]: every value from the first to the last */
    if (label.range) {
        auto constant = case_label_value(label.last, *switch_type);
        if (constant)
            last = *constant;
        else if (constant.failure().why == Failure::Diagnosed)
            ill_formed = true;
        else
            return constant.failure();
    }
    auto labeled = labeled_by(written);
    if (!labeled)
        return labeled.failure();
    if (!reached)
        return reached.failure();
    /* (no label of the switch's: its other labels are still compared) */
    if (ill_formed) {
        context.ill_formed_cases++;
        return *labeled;
    }
    /* (clang's place of a case: its value) */
    Location at = context.location(written);
    if (label.value)
        at = context.location(label.value);
    return new (context) CaseNode(at, value, last, *labeled);
}

/* [stmt.switch]/2: the case's constant-expression "shall be a converted
   constant expression ([expr.const]) of the adjusted type of the switch
   condition"; [expr.const]/10 allows no narrowing conversion
   ([dcl.init.list]/7): of an integer, a value the switch's type cannot
   represent (clang's message) */
Checked StatementRules::case_fits(Location at, Expression value,
                                  Type switch_type)
{
    FundamentalType from = value.type().unqualified().fundamental_type();
    FundamentalType to = switch_type.representation();
    /* (a signed value fits every signed type as wide) */
    if (from == FundamentalType::None || to == FundamentalType::None ||
        from == to || !context.has(LanguageFeature::ListInitialization))
        return done;
    auto constant = InitializationRules(context).constant_value(value);
    if (!constant)
        return constant.failure();
    if (!*constant)
        return done;
    ConstantValue v = **constant;
    ConstantValue made = context.converted_value(v, from, to).value;
    if (context.same_number(v, from, made, to))
        return done;
    return context.ill_formed(
        at, "stmt.switch",
        "case value evaluates to {}, which cannot be narrowed to type '{}'",
        context.shown_integer(v, from), switch_type);
}

/* [stmt.break]/1: "The break statement shall occur only in an
   iteration-statement or a switch statement"; [stmt.cont]/1: "The
   continue statement shall occur only in an iteration-statement" */
Analysed<Statement> StatementRules::break_or_continue(syntax::Jump written,
                                                      bool is_break)
{
    Location at = context.location(written);
    if (is_break) {
        if (context.nesting.breakable == 0)
            return context.ill_formed(at, "stmt.break",
                                      "'break' statement not in loop or "
                                      "switch statement");
        return new (context) JumpNode(StatementKind::Break, at);
    }
    if (context.nesting.loops == 0)
        return context.ill_formed(at, "stmt.cont",
                                  "'continue' statement not in loop "
                                  "statement");
    return new (context) JumpNode(StatementKind::Continue, at);
}

} // namespace cplusplus::sema2
