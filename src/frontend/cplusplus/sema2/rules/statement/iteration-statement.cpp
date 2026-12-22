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
#include "../../context/statement-nodes.h"
#include "statements.h"

#include <algorithm>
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
    auto body = substatement(written);
    if (!body)
        return body.failure();
    if (Checked checked = fallthrough_not_last(*body); !checked)
        return checked.failure();
    return *body;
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
        /* (its own scope, empty: the body's is not the enclosing
           block's outermost, [basic.scope.block]/3) */
        BlockScope block(context);
        auto body = loop_body(parts.body);
        if (!body)
            return body.failure();
        auto condition = bool_condition(parts.condition);
        if (!condition)
            return condition.failure();
        return new (context) LoopNode(StatementKind::Do, at, none_value,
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
        return new (context) LoopNode(StatementKind::While, at, none_value,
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
    return new (context)
        LoopNode(StatementKind::For, at, *init, condition, increment, *body);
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
    inner.guarded = false;
    inner.switch_type = promoted.type().unqualified();
    inner.switch_outer = context.scope();
    Restore<Context::Nesting> nesting(context.nesting, inner);
    auto body = substatement(parts.then);
    if (!body)
        return body.failure();
    if (Checked distinct = distinct_cases(*body, *inner.switch_type); !distinct)
        return distinct.failure();
    if (body->kind() == StatementKind::Compound)
        if (Checked checked = fallthrough_precedes_label(*body, true); !checked)
            return checked.failure();
    return new (context)
        LoopNode(StatementKind::Switch, context.location(written), init,
                 promoted, none_value, *body);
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
        if (label.case_value())
            continue;
        if (!first_default) {
            first_default = label;
            continue;
        }
        failed = context.ill_formed(label.where(), "stmt.switch",
                                    "multiple default labels in one switch");
        context.note(first_default->where(), "previous case defined here");
    }
    /* (clang's order: the values sorted, in the switch type's order, a
       duplicate's previous case the one before it among its equals) */
    bool is_signed =
        type.is_enumeration() || context.is_signed(type.representation());
    struct Keyed {
        /* (a signed value with its sign bit flipped: sorted as unsigned) */
        uint64_t key;
        uint32_t order;
    };
    uint64_t flip = 0;
    if (is_signed)
        flip = uint64_t{1} << 63;
    OwnedArray<Keyed> keyed;
    for (uint32_t i = 0; i < labels.size(); i++)
        if (auto value = labels[i].case_value())
            keyed.append({.key = *value ^ flip, .order = i});
    std::sort(keyed.begin(), keyed.end(), [](const Keyed &x, const Keyed &y) {
        return x.key < y.key || (x.key == y.key && x.order < y.order);
    });
    for (uint32_t i = 1; i < keyed.size(); i++) {
        if (keyed[i].key != keyed[i - 1].key)
            continue;
        Statement label = labels[keyed[i].order];
        failed = context.ill_formed(
            label.where(), "stmt.switch", "duplicate case value '{}'",
            ModelInteger{.value = *label.case_value(), .is_signed = is_signed});
        context.note(labels[keyed[i - 1].order].where(),
                     "previous case defined here");
    }
    if (failed)
        return *failed;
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
    /* [except.pre]/3: "a goto or switch statement shall not be used to
       transfer control into a try block or into a handler" */
    if (context.nesting.guarded)
        return context.not_yet(written, "except.pre",
                               "a jump into a try block or a handler");
    if (!context.nesting.case_here)
        return context.not_yet(written, "stmt.switch",
                               "a case label in a nested statement");
    if (Checked checked = jump_into_scope(written); !checked)
        return checked.failure();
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
        if (Checked checked = case_fits(operand, *prvalue, *switch_type);
            !checked)
            return checked.failure();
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
    return new (context) CaseNode(at, value, *labeled);
}

/* [stmt.dcl]/3: "A program that jumps from a point where a variable with
   automatic storage duration is not in scope to a point where it is in
   scope is ill-formed unless the variable has vacuous initialization":
   the switch's jump to the label at `written`, past the variables declared
   so far in the scopes the label is in, inside the switch's body (a block
   that ended took its variables with it).  [basic.life]/1: "A variable is
   said to have vacuous initialization if it is default-initialized and,
   if it is of class type or a (possibly multi-dimensional) array thereof,
   that class type has a trivial default constructor"; clang also refuses
   to bypass a non-trivial destructor (the jump's note) */
Checked StatementRules::jump_into_scope(LabeledStatement written)
{
    for (Optional<Scope> s = context.scope();
         s && !(s == context.nesting.switch_outer); s = s->enclosing())
        for (Declaration d : *s) {
            auto v = d.as_variable();
            if (!v || v->storage_duration() != StorageDuration::Automatic)
                continue;
            Type type = v->type();
            while (auto array = type.as_array())
                type = array->element();
            auto class_ = type.as_class();
            /* (default-initialized: no initializer, or a class's
               constructor called with no arguments) */
            Optional<Expression> initializer = v->initializer();
            bool vacuous = !initializer;
            if (initializer &&
                initializer->kind() == ExpressionKind::Construct) {
                auto arguments = initializer->arguments();
                vacuous = !(arguments.begin() != arguments.end());
            }
            if (class_ && !class_->has_trivial_default_constructor())
                vacuous = false;
            const char *bypasses = "jump bypasses variable initialization";
            if (vacuous) {
                if (!class_ || !class_->has_nontrivial_destructor())
                    continue;
                bypasses =
                    "jump bypasses variable with a non-trivial destructor";
            }
            Failed failed = context.ill_formed(
                written, "stmt.dcl",
                "cannot jump from switch statement to this case label");
            context.note(v->where(), "{}", bypasses);
            return failed;
        }
    return done;
}

/* [stmt.switch]/2: the case's constant-expression "shall be a converted
   constant expression ([expr.const]) of the adjusted type of the switch
   condition"; [expr.const]/10 allows no narrowing conversion
   ([dcl.init.list]/7): of an integer, a value the switch's type cannot
   represent (clang's message) */
Checked StatementRules::case_fits(SyntaxElement operand, Expression value,
                                  Type switch_type)
{
    FundamentalType from = value.type().unqualified().fundamental_type();
    FundamentalType to = switch_type.representation();
    if (from == FundamentalType::None || to == FundamentalType::None ||
        from == to || context.width(from) > 64 || context.width(to) > 64)
        return done;
    auto constant = InitializationRules(context).constant_value(value);
    if (!constant)
        return constant.failure();
    if (!*constant)
        return done;
    uint64_t v = **constant;
    bool negative = context.is_signed(from) && static_cast<int64_t>(v) < 0;
    unsigned width = context.width(to);
    bool fits = true;
    if (negative) {
        fits = context.is_signed(to) &&
               (width == 64 ||
                static_cast<int64_t>(v) >= -(int64_t{1} << (width - 1)));
    } else {
        uint64_t max = ~uint64_t{0};
        if (context.is_signed(to))
            max = (uint64_t{1} << (width - 1)) - 1;
        else if (width < 64)
            max = (uint64_t{1} << width) - 1;
        fits = v <= max;
    }
    if (fits)
        return done;
    return context.ill_formed(
        operand, "stmt.switch",
        "case value evaluates to {}, which cannot be narrowed to type '{}'",
        ModelInteger{.value = v, .is_signed = context.is_signed(from)},
        switch_type);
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
