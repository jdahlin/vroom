/*
 * selection-statement.cpp: [stmt.select] Selection statements, with [stmt.if]
 * and [stmt.switch].
 *
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 *
 * [stmt.select]/1: "In clause [stmt.stmt], the term substatement refers to
 * the contained statement or statements": an else belongs to the innermost
 * if that has none ([stmt.if]/1's "the second substatement").  The names
 * the init-statement and the condition declare are local to the statement
 * ([basic.scope.block]/3).  The init-statement is P0305R1's (C++17) and if
 * constexpr P0292R2's; before them both are [ext.clang] clang's extensions,
 * P9's, as is P1938R3's if consteval (C++23).
 */
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{
namespace
{

/*
 * The parts of a selection-statement or iteration-statement between its
 * parentheses: the init-statement and condition of if and switch, or
 * for's init-statement, condition and expression.
 */

struct StatementParts {
    SyntaxElement init, condition, expression, body, otherwise;
    bool has_init = false, has_condition = false, has_expression = false,
         has_otherwise = false;
};
} // namespace

/*
 * P1938R3 (C++23), [stmt.if]: "if !_opt consteval
 * compound-statement (else statement)_opt".  The substatement taken when the
 * context is manifestly constant-evaluated ([expr.const]/14), the first
 * (after !, the second), is in an immediate function context; the node's b is
 * that one and c the one run at run time (op 2).
 */
AnalysisResult SemanticAnalysis::consteval_if_statement(SelectionStatement n,
                                                        SemanticIndex &built)
{
    bool negated =
        first_element(n.elements(1)).is(PreprocessingOpOrPunc::Exclamation);
    uint32_t first = 2;
    if (negated)
        first = 3;
    if (first >= n.size())
        return not_supported_because(n, "stmt.if",
                                     "an if consteval with too few parts");
    TokenIndex at = first_element(n.elements()).token();
    SemanticIndex evaluated = {}, run = {};
    AnalysisResult result = AnalysisResult::WellFormed;
    {
        ScopedValue<bool> immediate(consteval_branch,
                                    consteval_branch || !negated);
        SemanticIndex made = {};
        result = worse(result,
                       substatement(first_element(n.elements(first)), 0, made));
        if (negated)
            run = made;
        else
            evaluated = made;
    }
    if (first + 2 < n.size()) {
        ScopedValue<bool> immediate(consteval_branch,
                                    consteval_branch || negated);
        SemanticIndex made = {};
        result =
            worse(result,
                  substatement(first_element(n.elements(first + 2)), 0, made));
        if (negated)
            evaluated = made;
        else
            run = made;
    }
    built = make<node::IfStatement>(
        at, {.substatement = evaluated, .otherwise = run, .mode = uint8_t{2}});
    return result;
}

/*
 * [stmt.select]/1:
 *
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 *
 * [stmt.if]/3 and [stmt.switch]/5: an init-statement's names are local to
 * the statement, as the condition's are ([basic.scope.block]/3).
 */
AnalysisResult SemanticAnalysis::selection_statement(SelectionStatement n,
                                                     SemanticIndex &built)
{
    if (n.size() >= 3 && first_element(n.elements()).is_token() &&
        (first_element(n.elements(1)).is(PreprocessingOpOrPunc::Exclamation) ||
         (first_element(n.elements(1)).is_token() &&
          first_element(n.elements(1)).keyword() ==
              StandardKeyword::Consteval)))
        return consteval_if_statement(n, built);
    if (n.size() < 5 || !first_element(n.elements()).is_token())
        return not_supported_because(
            n, "stmt.if", "a selection statement with too few parts");
    /* [stmt.if]/1: if constexpr */
    bool constexpr_if =
        first_element(n.elements(1)).is_token() &&
        first_element(n.elements(1)).keyword() == StandardKeyword::Constexpr;
    uint32_t open = 1;
    if (constexpr_if)
        open = 2;
    if (n.size() < open + 4 || !first_element(n.elements(open))
                                    .is(PreprocessingOpOrPunc::LeftParenthesis))
        return not_supported_because(n, "stmt.if", "a missing parenthesis");
    bool is_switch =
        first_element(n.elements()).keyword() == StandardKeyword::Switch;
    StatementParts parts;
    uint32_t i = open + 1;
    OwnedArray<SyntaxElement> inside;
    OwnedArray<SyntaxElement> part;
    listed_elements(n, part);
    for (; i < part.size(); i++) {
        if (part[i].is(PreprocessingOpOrPunc::RightParenthesis))
            break;
        inside.append(part[i]);
    }
    if (i + 1 >= n.size() || inside.empty() || inside.size() > 2)
        return not_supported_because(
            n, "stmt.select", "a parenthesized condition of unexpected shape");
    if (inside.size() == 2) {
        parts.has_init = true;
        parts.init = inside[0];
    }
    parts.condition = inside[inside.size() - 1];
    parts.body = part[i + 1];
    if (i + 3 < n.size()) {
        parts.has_otherwise = true;
        parts.otherwise = part[i + 3];
    }
    EntityIndex outer = current_scope, statement_scope = 0;
    if ((parts.has_init && !parts.init.is(SyntaxKind::ExpressionStatement)) ||
        parts.condition.is(SyntaxKind::Condition))
        statement_scope = open_scope(0, false);
    AnalysisResult result = AnalysisResult::WellFormed;
    SemanticIndex init = {}, body = {}, otherwise = {};
    if (parts.has_init)
        result = with_value(declarations_claimable, false,
                            [&] { return statement(parts.init, init); });
    ExpressionMeaning m;
    AnalysisResult c = condition(parts.condition, is_switch, m);
    result = worse(result, c);
    TokenIndex at = first_element(n.elements()).token();
    if (constexpr_if) {
        /* [stmt.if]/2: "The condition shall be a contextually converted
           constant expression of type bool"; "If the value of the converted
           condition is false, the first substatement is a discarded
           statement, otherwise the second substatement, if present, is a
           discarded statement." */
        bool constant = false;
        /* (a declaration's: its converted value, [stmt.pre]/4, the
           variable's initialization the statement's to keep) */
        ExpressionMeaning value = m;
        if (c == AnalysisResult::WellFormed &&
            parts.condition.is(SyntaxKind::Condition)) {
            value.node = semantics[m.node]
                             .as<SemanticNode::Kind::ConditionDeclaration>()
                             .condition();
            value.entity = 0;
            value.evaluation = Constness::Unknown;
        }
        if (c == AnalysisResult::WellFormed)
            result = worse(result, constant_expression(node_of(parts.condition),
                                                       value, constant));
        if (c == AnalysisResult::WellFormed && !constant &&
            result == AnalysisResult::WellFormed)
            result = ill_formed(node_of(parts.condition),
                                "the condition of if constexpr shall be a "
                                "contextually converted constant expression "
                                "of type bool",
                                "stmt.if");
        /* [dcl.type.auto.deduct]/2: only a non-discarded return statement
           deduces; which substatement is discarded is not known when the
           condition is not analysed (or not constant yet): neither is */
        if (result == AnalysisResult::Unsupported && function_state.deducing) {
            current_scope = outer;
            built = make<node::IfStatement>(
                at, {.condition = m.node, .init = init});
            return worse(result, AnalysisResult::Unsupported);
        }
        bool taken = constant && value.value != 0;
        /* (no call of the conversion at run time: the declaration, then the
           value it gave, [impl.clang]) */
        if (constant && result == AnalysisResult::WellFormed &&
            parts.condition.is(SyntaxKind::Condition)) {
            value.evaluation = Constness::Constant;
            const SemanticIndex folded =
                make<node::Constant>(value, semantics[m.node].at);
            m.node = semantics.with(m.node, [&](SemanticNode &changed) {
                changed.edit<SemanticNode::Kind::ConditionDeclaration>()
                    .set_condition(folded);
            });
        }
        /* "During the instantiation of an enclosing templated entity, if
           the condition is not value-dependent after its instantiation, the
           discarded substatement (if any) is not instantiated": it is
           not analysed then.  Elsewhere it is analysed, but not odr-used
           (here: as an unevaluated operand). */
        bool templated = instantiation_depth != 0;
        auto substatement_of = [&](SyntaxElement s, bool discarded,
                                   SemanticIndex &node) {
            if (!discarded)
                return substatement(s, statement_scope, node);
            /* (a statement of the tree that does nothing, not an absent
               one) */
            node = make<node::NullStatement>(s.first_token());
            if (templated)
                return AnalysisResult::WellFormed;
            ScopedValue<unsigned> unused(unevaluated, unevaluated + 1);
            ScopedValue<bool> skipped(function_state.discarded, true);
            SemanticIndex dropped = {};
            return substatement(s, statement_scope, dropped);
        };
        bool known = constant;
        /* (in an instantiation, a condition the analysis could not decide
           (refused) leaves which substatement is discarded unknown: neither
           is instantiated, so that a discarded one's errors are not
           reported in place of the refusal, LLVM's
           if constexpr (HasCachedHash<NodeTy>::value) N->recalculateHash()) */
        if (!known && templated && result == AnalysisResult::Unsupported) {
            current_scope = outer;
            built = make<node::IfStatement>(
                at, {.condition = m.node, .init = init});
            return result;
        }
        result =
            worse(result, substatement_of(parts.body, known && !taken, body));
        if (parts.has_otherwise)
            result = worse(result, substatement_of(parts.otherwise,
                                                   known && taken, otherwise));
        current_scope = outer;
        /* the substatement the condition selects, as for a constant condition below: code
           generation emits only it, no test of the condition at run time (not a declaration,
           whose variable the substatement may name) */
        bool folds = false;
        uint64_t folded = 0;
        if (known && result == AnalysisResult::WellFormed &&
            !parts.condition.is(SyntaxKind::Condition)) {
            folds = true;
            folded = taken;
        }
        built = make<node::IfStatement>(at, {.condition = m.node,
                                             .substatement = body,
                                             .otherwise = otherwise,
                                             .init = init,
                                             .mode = uint8_t{folds},
                                             .selected = folded});
        return result;
    }
    if (!is_switch) {
        result = worse(result, substatement(parts.body, statement_scope, body));
        if (parts.has_otherwise)
            result = worse(result, substatement(parts.otherwise,
                                                statement_scope, otherwise));
        current_scope = outer;
        /* [impl.clang]: CodeGen folds a condition that evaluates to a
           constant (CodeGenFunction::EmitIfStmt's
           ConstantFoldsToSimpleInteger) and emits only the substatement
           it selects, even at -O0: the variables read only in the
           condition are not referred to, so not emitted */
        ConstantValue v;
        bool folds = false;
        uint64_t folded = 0;
        if (c == AnalysisResult::WellFormed &&
            result == AnalysisResult::WellFormed &&
            !parts.condition.is(SyntaxKind::Condition) &&
            evaluate_value(m.node, v, false) == Constness::Constant &&
            v.kind == ConstantValue::Kind::Integer) {
            folds = true;
            folded = v.integer != 0;
        }
        built = make<node::IfStatement>(at, {.condition = m.node,
                                             .substatement = body,
                                             .otherwise = otherwise,
                                             .init = init,
                                             .mode = uint8_t{folds},
                                             .selected = folded});
        return result;
    }
    SwitchRecord sw;
    if (c == AnalysisResult::WellFormed)
        sw.type = fundamental_of(m.type);
    if (c == AnalysisResult::WellFormed)
        sw.enumeration = switched_enumeration;
    sw.point.scope = current_scope;
    sw.point.at = part[i].token();
    sw.first_value = function_state.case_values.size();
    function_state.switches.append(sw);
    function_state.breakable++;
    result = worse(result, substatement(parts.body, statement_scope, body));
    function_state.breakable--;
    function_state.case_values.resize(sw.first_value);
    function_state.switches.resize(function_state.switches.size() - 1);
    current_scope = outer;
    built = make<node::SwitchStatement>(
        at, {.condition = m.node, .substatement = body, .init = init});
    /* [impl.clang]: CodeGen folds a switch's condition as an if's
       (CodeGenFunction::EmitSwitchStmt): the converted value of a condition
       that declares too, its declaration kept.  The condition stays in the
       tree: a constant evaluation of the function evaluates it
       ([expr.const]/5), where std::is_constant_evaluated() differs */
    if (c == AnalysisResult::WellFormed &&
        result == AnalysisResult::WellFormed) {
        SemanticIndex condition_value = m.node;
        if (parts.condition.is(SyntaxKind::Condition))
            condition_value =
                semantics[m.node]
                    .as<SemanticNode::Kind::ConditionDeclaration>()
                    .condition();
        ConstantValue v;
        if (evaluate_value(condition_value, v, false) == Constness::Constant &&
            v.kind == ConstantValue::Kind::Integer) {
            ExpressionMeaning value = m;
            value.node = condition_value;
            value.entity = 0;
            value.value = static_cast<uint64_t>(v.integer);
            value.evaluation = Constness::Constant;
            const SemanticIndex folded =
                make<node::Constant>(value, semantics[m.node].at);
            built = semantics.with(built, [&](SemanticNode &changed) {
                changed.edit<SemanticNode::Kind::SwitchStatement>()
                    .set_constant_condition(folded);
            });
        }
    }
    return result;
}

} // namespace cplusplus
