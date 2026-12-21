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
#include "statements.h"
#include "../../context/restore.h"
#include "../conversion/standard-conversions.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [stmt.pre]/6: "The value of a condition that is an expression is the
   value of the expression, contextually converted to bool for statements
   other than switch; if that conversion is ill-formed, the program is
   ill-formed."  (a condition that declares a variable is not analysed
   yet) */
Analysed<Expression> StatementRules::bool_condition(SyntaxElement written)
{
    if (written.is(SyntaxKind::Condition))
        return context.not_yet(written, "stmt.pre",
                               "a condition that declares a variable");
    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto condition = expressions.expression(written);
    if (!condition)
        return condition.failure();
    auto converted = expressions.contextually_converted(written, *condition);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return expressions.not_contextually_bool(written, *condition);
    if (context.binary_count() != binaries)
        InitializationRules(context).check_full_expression(**converted);
    return **converted;
}

/* [stmt.iter]/2: "The substatement in an iteration-statement implicitly
   defines a block scope"; break and continue in it are the loop's */
Analysed<Statement> StatementRules::loop_body(SyntaxElement written)
{
    Context::Nesting inner = context.nesting;
    inner.loops++;
    inner.breakable++;
    inner.case_here = false;
    Restore<Context::Nesting> nesting(context.nesting, inner);
    return substatement(written);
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
        return context.not_yet(written, "stmt.ranged",
                               "a range-based for statement");
    if (parts.keyword == StandardKeyword::Do) {
        auto body = loop_body(parts.body);
        if (!body)
            return body.failure();
        auto condition = bool_condition(parts.condition);
        if (!condition)
            return condition.failure();
        return context.loop_statement(StatementKind::Do, at, none_value,
                                      *condition, none_value, *body);
    }
    if (parts.keyword == StandardKeyword::While) {
        BlockScope block(context);
        auto condition = bool_condition(parts.condition);
        if (!condition)
            return condition.failure();
        auto body = loop_body(parts.body);
        if (!body)
            return body.failure();
        return context.loop_statement(StatementKind::While, at, none_value,
                                      *condition, none_value, *body);
    }
    /* [stmt.for]/1: the init-statement's names are in scope to the end of
       the statement */
    BlockScope block(context);
    auto init = statement(syntax::Statement(parts.init));
    if (!init)
        return init.failure();
    Optional<Expression> condition;
    if (parts.condition) {
        auto analysed = bool_condition(parts.condition);
        if (!analysed)
            return analysed.failure();
        condition = *analysed;
    }
    Optional<Expression> increment;
    if (parts.increment) {
        auto analysed = ExpressionRules(context).expression(parts.increment);
        if (!analysed)
            return analysed.failure();
        increment = *analysed;
    }
    auto body = loop_body(parts.body);
    if (!body)
        return body.failure();
    return context.loop_statement(StatementKind::For, at, *init, condition,
                                  increment, *body);
}

/* [stmt.switch]/2: "The condition shall be of integral type, enumeration
   type, or class type."  /5: "When the switch statement is executed, its
   condition is evaluated.  If one of the case constants has the same
   value as the condition, control is passed to the statement following
   the matched case label.  If no case constant matches the condition,
   and if there is a default label, control passes to the statement
   labeled by the default label." */
Analysed<Statement>
StatementRules::switch_statement(SelectionStatement written,
                                 syntax::SelectionParts parts)
{
    if (parts.condition.is(SyntaxKind::Condition))
        return context.not_yet(parts.condition, "stmt.pre",
                               "a condition that declares a variable");
    BlockScope block(context);
    Optional<Statement> init;
    if (parts.init) {
        auto analysed = statement(syntax::Statement(parts.init));
        if (!analysed)
            return analysed.failure();
        init = *analysed;
    }
    ExpressionRules expressions(context);
    auto condition = expressions.expression(parts.condition);
    if (!condition)
        return condition.failure();
    if (condition->type().as_class())
        return context.not_yet(parts.condition, "stmt.switch",
                               "a condition of class type");
    auto value = InitializationRules(context).pointer_value(*condition);
    if (!value)
        return value.failure();
    Type type = value->type().unqualified();
    if (!type.is_integral() && !type.is_enumeration())
        return context.ill_formed(written, "stmt.switch",
                                  "statement requires expression of "
                                  "integer type ('{}' invalid)",
                                  condition->type());
    /* /5: "Integral promotions are performed." */
    Expression promoted = *value;
    if (!type.is_scoped_enumeration()) {
        ConversionRules conversions(context);
        promoted = conversions.promote_enumeration(promoted);
        promoted =
            conversions.integral(promoted, conversions.promoted(promoted));
    }
    Context::Nesting inner = context.nesting;
    inner.breakable++;
    inner.case_here = true;
    inner.switch_type = promoted.type().unqualified();
    Restore<Context::Nesting> nesting(context.nesting, inner);
    auto body = substatement(parts.then);
    if (!body)
        return body.failure();
    if (Checked distinct = distinct_cases(*body, *inner.switch_type); !distinct)
        return distinct.failure();
    if (body->kind() == StatementKind::Compound)
        if (Checked checked = fallthrough_precedes_label(*body, true); !checked)
            return checked.failure();
    return context.loop_statement(StatementKind::Switch,
                                  context.location(written), init, promoted,
                                  none_value, *body);
}

/* [stmt.switch]/2: "No two of the case constants in the same switch shall
   have the same value after conversion."  /3: "There shall be at most one
   label of the form default : within a switch statement." */
Checked StatementRules::distinct_cases(Statement body, Type type)
{
    struct Seen {
        Context &context;
        ScratchFrame<Statement> &cases;
        bool is_signed = false;
        /* clang's order: the default labels as they come, then the
           values */
        bool defaults = false;
        Optional<Failed> failed;
        void operator()(Statement label)
        {
            Optional<uint64_t> value = label.case_value();
            if (value.has_value() == defaults)
                return;
            for (Statement earlier : cases) {
                Optional<uint64_t> other = earlier.case_value();
                if (value.has_value() != other.has_value() ||
                    (value && *value != *other))
                    continue;
                if (value)
                    failed = context.ill_formed(
                        label.where(), "stmt.switch",
                        "duplicate case value '{}'",
                        ModelInteger{.value = *value, .is_signed = is_signed});
                else
                    failed = context.ill_formed(label.where(), "stmt.switch",
                                                "multiple default labels in "
                                                "one switch");
                context.note(earlier.where(), "previous case defined here");
                break;
            }
            cases.append(label);
        }
    };
    ScratchFrame<Statement> cases(context.scratch);
    Seen seen{.context = context,
              .cases = cases,
              .is_signed = type.is_enumeration() ||
                           context.is_signed(type.representation()),
              .defaults = true};
    each_case(body, seen);
    seen.defaults = false;
    each_case(body, seen);
    if (seen.failed)
        return *seen.failed;
    return done;
}

/* [stmt.label]/2: "A case or default label shall occur only in a switch
   statement."  [stmt.switch]/2: "Any statement within the switch
   statement can be labeled with one or more case labels as follows:
   case constant-expression : where the constant-expression shall be a
   converted constant expression ([expr.const]) of the adjusted type of
   the switch condition." */
Analysed<Statement> StatementRules::labeled_statement(LabeledStatement written)
{
    syntax::LabelKind label = syntax::label_kind(written);
    if (label.keyword == StandardKeyword::Goto)
        return context.not_yet(written, "stmt.label", "a label");
    if (label.range)
        return context.not_yet(written, "stmt.switch", "a GNU case range");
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
    if (!context.nesting.case_here)
        return context.not_yet(written, "stmt.switch",
                               "a case label in a nested statement");
    Optional<uint64_t> value;
    if (label.keyword == StandardKeyword::Case) {
        SyntaxElement operand = label.value;
        auto analysed = ExpressionRules(context).expression(operand);
        if (!analysed)
            return analysed.failure();
        InitializationRules initialization(context);
        auto prvalue = initialization.pointer_value(*analysed);
        if (!prvalue)
            return prvalue.failure();
        Type from = prvalue->type().unqualified();
        if (switch_type->is_scoped_enumeration() ||
            from.is_scoped_enumeration()) {
            if (!(from == *switch_type))
                return context.not_yet(operand, "stmt.switch",
                                       "a case value of another "
                                       "enumeration");
        } else if (!from.is_integral() && !from.is_enumeration()) {
            return context.ill_formed(operand, "expr.const",
                                      "expression is not an integral "
                                      "constant expression");
        }
        Expression converted = *prvalue;
        if (!(from == *switch_type)) {
            auto arithmetic =
                ConversionRules(context).arithmetic(*prvalue, *switch_type);
            if (!arithmetic)
                return arithmetic.failure();
            if (*arithmetic)
                converted = **arithmetic;
        }
        auto constant = initialization.constant_value(converted);
        if (!constant)
            return constant.failure();
        if (!*constant)
            return context.ill_formed(operand, "expr.const",
                                      "expression is not an integral "
                                      "constant expression");
        value = **constant;
    }
    auto labeled = statement(written.statement());
    if (!labeled)
        return labeled.failure();
    /* (clang's place of a case: its value) */
    Location at = context.location(written);
    if (label.value)
        at = context.location(label.value);
    return context.case_statement(at, value, *labeled);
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
        return context.jump(StatementKind::Break, at);
    }
    if (context.nesting.loops == 0)
        return context.ill_formed(at, "stmt.cont",
                                  "'continue' statement not in loop "
                                  "statement");
    return context.jump(StatementKind::Continue, at);
}

} // namespace cplusplus::sema2
