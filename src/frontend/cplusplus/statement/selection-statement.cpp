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
#include "ambiguity-resolution.h"

namespace cplusplus
{

node_index parser::selection_statement()
{
    size_t mark = begin_node();
    token_index first = position;
    const implementation_defined_behavior &b = tokens.files.behavior;
    bool if_ = at(standard_keyword::if_);
    add_token();
    if (if_ && at(standard_keyword::constexpr_)) {
        if (!b.has(language_feature::constexpr_if))
            return beyond_this_step();
        add_token();
    } else if (if_ && (at(standard_keyword::consteval_) ||
                       at(preprocessing_op_or_punc::EXCLAMATION))) {
        /* P1938R3 (C++23), [stmt.if]: if !_opt consteval compound-statement
           (else compound-statement)_opt: no parentheses, and both
           substatements are compound-statements (clang: "expected { after
           else"); n4861 has not got it yet */
        accept(preprocessing_op_or_punc::EXCLAMATION);
        if (!accept(standard_keyword::consteval_))
            return expected("'consteval' after 'if !'", "stmt.if");
        if (!at(preprocessing_op_or_punc::LEFT_BRACE))
            return expected("a compound-statement after 'if consteval'",
                            "stmt.if");
        compound_statement();
        if (failed())
            return 0;
        if (accept(standard_keyword::else_)) {
            if (!at(preprocessing_op_or_punc::LEFT_BRACE))
                return expected("a compound-statement after else of an "
                                "if consteval",
                                "stmt.if");
            compound_statement();
            if (failed())
                return 0;
        }
        return finish_node(syntax_kind::selection_statement, mark, first);
    }
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
        if (if_)
            return expected("'(' after if", "stmt.if");
        return expected("'(' after switch", "stmt.switch");
    }
    declarative_region statement_scope(names, scope_kind::block);
    if (scan_parenthesized(*this).semicolons) {
        if (!b.has(language_feature::selection_init_statement))
            return beyond_this_step();
        init_statement();
        if (failed())
            return 0;
    }
    condition(preprocessing_op_or_punc::RIGHT_PARENTHESIS);
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' after the condition", "stmt.select");
    substatement();
    if (failed())
        return 0;
    if (if_ && accept(standard_keyword::else_)) {
        substatement();
        if (failed())
            return 0;
    }
    return finish_node(syntax_kind::selection_statement, mark, first);
}

/* ---- semantic analysis ---------------------------------------------- */

/*
 * The parts of a selection-statement or iteration-statement between its
 * parentheses: the init-statement and condition of if and switch, or
 * for's init-statement, condition and expression.
 */
namespace
{

struct statement_parts {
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
analysis_result semantic_analysis::consteval_if_statement(SelectionStatement n,
                                                          uint32_t &built)
{
    bool negated = n[1].is(preprocessing_op_or_punc::EXCLAMATION);
    uint32_t first = 2;
    if (negated)
        first = 3;
    if (first >= n.size())
        return not_supported_because(n, "stmt.if",
                                     "an if consteval with too few parts");
    token_index at = n[0].token();
    uint32_t evaluated = 0, run = 0;
    analysis_result result = analysis_result::well_formed;
    {
        scoped_value<bool> immediate(consteval_branch,
                                     consteval_branch || !negated);
        uint32_t made = 0;
        result = worse(result, substatement(n[first], 0, made));
        if (negated)
            run = made;
        else
            evaluated = made;
    }
    if (first + 2 < n.size()) {
        scoped_value<bool> immediate(consteval_branch,
                                     consteval_branch || negated);
        uint32_t made = 0;
        result = worse(result, substatement(n[first + 2], 0, made));
        if (negated)
            evaluated = made;
        else
            run = made;
    }
    built =
        statement_node(semantic_kind::if_statement, at, 0, evaluated, run, 0);
    semantics[built].op = 2;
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
analysis_result semantic_analysis::selection_statement(SelectionStatement n,
                                                       uint32_t &built)
{
    if (n.size() >= 3 && n[0].is_token() &&
        (n[1].is(preprocessing_op_or_punc::EXCLAMATION) ||
         (n[1].is_token() && n[1].keyword() == standard_keyword::consteval_)))
        return consteval_if_statement(n, built);
    if (n.size() < 5 || !n[0].is_token())
        return not_supported_because(
            n, "stmt.if", "a selection statement with too few parts");
    /* [stmt.if]/1: if constexpr */
    bool constexpr_if =
        n[1].is_token() && n[1].keyword() == standard_keyword::constexpr_;
    uint32_t open = 1;
    if (constexpr_if)
        open = 2;
    if (n.size() < open + 4 ||
        !n[open].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return not_supported_because(n, "stmt.if", "a missing parenthesis");
    bool is_switch = n[0].keyword() == standard_keyword::switch_;
    statement_parts parts;
    uint32_t i = open + 1;
    owned_array<SyntaxElement> inside;
    for (; i < n.size(); i++) {
        if (n[i].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
            break;
        inside.append(n[i]);
    }
    if (i + 1 >= n.size() || inside.empty() || inside.size() > 2)
        return not_supported_because(
            n, "stmt.select", "a parenthesized condition of unexpected shape");
    if (inside.size() == 2) {
        parts.has_init = true;
        parts.init = inside[0];
    }
    parts.condition = inside[inside.size() - 1];
    parts.body = n[i + 1];
    if (i + 3 < n.size()) {
        parts.has_otherwise = true;
        parts.otherwise = n[i + 3];
    }
    entity_index outer = current_scope, statement_scope = 0;
    if ((parts.has_init && !parts.init.is(syntax_kind::expression_statement)) ||
        parts.condition.is(syntax_kind::condition))
        statement_scope = open_scope(0, false);
    analysis_result result = analysis_result::well_formed;
    uint32_t init = 0, body = 0, otherwise = 0;
    if (parts.has_init) {
        bool claimable = declarations_claimable;
        declarations_claimable = false;
        result = statement(parts.init, init);
        declarations_claimable = claimable;
    }
    expression_meaning m;
    analysis_result c = condition(parts.condition, is_switch, m);
    result = worse(result, c);
    token_index at = n[0].token();
    if (constexpr_if) {
        /* [stmt.if]/2: "The condition shall be a contextually converted
           constant expression of type bool"; "If the value of the converted
           condition is false, the first substatement is a discarded
           statement, otherwise the second substatement, if present, is a
           discarded statement." */
        bool constant = false;
        /* (a declaration's: its converted value, [stmt.pre]/4, the
           variable's initialization the statement's to keep) */
        expression_meaning value = m;
        if (c == analysis_result::well_formed &&
            parts.condition.is(syntax_kind::condition)) {
            value.node = semantics[m.node].b;
            value.entity = 0;
            value.evaluation = constness::unknown;
        }
        if (c == analysis_result::well_formed)
            result = worse(result, constant_expression(node_of(parts.condition),
                                                       value, constant));
        if (c == analysis_result::well_formed && !constant &&
            result == analysis_result::well_formed)
            result = ill_formed(node_of(parts.condition),
                                "the condition of if constexpr shall be a "
                                "contextually converted constant expression "
                                "of type bool",
                                "stmt.if");
        /* [dcl.type.auto.deduct]/2: only a non-discarded return statement
           deduces; which substatement is discarded is not known when the
           condition is not analysed (or not constant yet): neither is */
        if (result == analysis_result::unsupported && function_state.deducing) {
            current_scope = outer;
            built = statement_node(semantic_kind::if_statement, at, m.node, 0,
                                   0, init);
            return worse(result, analysis_result::unsupported);
        }
        bool taken = constant && value.value != 0;
        /* (no call of the conversion at run time: the declaration, then the
           value it gave, [impl.clang]) */
        if (constant && result == analysis_result::well_formed &&
            parts.condition.is(syntax_kind::condition)) {
            const uint32_t folded = expression_node(
                semantic_kind::constant, value, semantics[m.node].at);
            semantics[folded].value = value.value;
            semantics[folded].evaluation = constness::constant;
            semantics[m.node].b = folded;
        }
        /* "During the instantiation of an enclosing templated entity, if
           the condition is not value-dependent after its instantiation, the
           discarded substatement (if any) is not instantiated": it is
           not analysed then.  Elsewhere it is analysed, but not odr-used
           (here: as an unevaluated operand). */
        bool templated = instantiation_depth != 0;
        auto substatement_of = [&](SyntaxElement s, bool discarded,
                                   uint32_t &node) {
            if (!discarded)
                return substatement(s, statement_scope, node);
            /* (a statement of the tree that does nothing, not an absent
               one) */
            node =
                statement_node(semantic_kind::null_statement, s.first_token());
            if (templated)
                return analysis_result::well_formed;
            scoped_value<unsigned> unused(unevaluated, unevaluated + 1);
            scoped_value<bool> skipped(function_state.discarded, true);
            uint32_t dropped = 0;
            return substatement(s, statement_scope, dropped);
        };
        bool known = constant;
        /* (in an instantiation, a condition the analysis could not decide
           (refused) leaves which substatement is discarded unknown: neither
           is instantiated, so that a discarded one's errors are not
           reported in place of the refusal, LLVM's
           if constexpr (HasCachedHash<NodeTy>::value) N->recalculateHash()) */
        if (!known && templated && result == analysis_result::unsupported) {
            current_scope = outer;
            built = statement_node(semantic_kind::if_statement, at, m.node, 0,
                                   0, init);
            return result;
        }
        result =
            worse(result, substatement_of(parts.body, known && !taken, body));
        if (parts.has_otherwise)
            result = worse(result, substatement_of(parts.otherwise,
                                                   known && taken, otherwise));
        current_scope = outer;
        built = statement_node(semantic_kind::if_statement, at, m.node, body,
                               otherwise, init);
        return result;
    }
    if (!is_switch) {
        result = worse(result, substatement(parts.body, statement_scope, body));
        if (parts.has_otherwise)
            result = worse(result, substatement(parts.otherwise,
                                                statement_scope, otherwise));
        current_scope = outer;
        built = statement_node(semantic_kind::if_statement, at, m.node, body,
                               otherwise, init);
        /* [impl.clang]: CodeGen folds a condition that evaluates to a
           constant (CodeGenFunction::EmitIfStmt's
           ConstantFoldsToSimpleInteger) and emits only the substatement
           it selects, even at -O0: the variables read only in the
           condition are not referred to, so not emitted */
        constant_value v;
        if (c == analysis_result::well_formed &&
            result == analysis_result::well_formed &&
            !parts.condition.is(syntax_kind::condition) &&
            evaluate_value(m.node, v, false) == constness::constant &&
            v.kind == constant_value_kind::integer) {
            semantics[built].op = 1;
            semantics[built].value = v.integer != 0;
        }
        return result;
    }
    switch_record sw;
    if (c == analysis_result::well_formed)
        sw.type = fundamental_of(m.type);
    if (c == analysis_result::well_formed)
        sw.enumeration = switched_enumeration;
    sw.point.scope = current_scope;
    sw.point.at = n[i].token();
    sw.first_value = function_state.case_values.size();
    function_state.switches.append(sw);
    function_state.breakable++;
    result = worse(result, substatement(parts.body, statement_scope, body));
    function_state.breakable--;
    function_state.case_values.resize(sw.first_value);
    function_state.switches.resize(function_state.switches.size() - 1);
    current_scope = outer;
    built = statement_node(semantic_kind::switch_statement, at, m.node, body, 0,
                           init);
    /* [impl.clang]: CodeGen folds a switch's condition as an if's
       (CodeGenFunction::EmitSwitchStmt): the converted value of a condition
       that declares too, its declaration kept.  The condition stays in the
       tree: a constant evaluation of the function evaluates it
       ([expr.const]/5), where std::is_constant_evaluated() differs */
    if (c == analysis_result::well_formed &&
        result == analysis_result::well_formed) {
        uint32_t condition_value = m.node;
        if (parts.condition.is(syntax_kind::condition))
            condition_value = semantics[m.node].b;
        constant_value v;
        if (evaluate_value(condition_value, v, false) == constness::constant &&
            v.kind == constant_value_kind::integer) {
            expression_meaning value = m;
            value.node = condition_value;
            value.entity = 0;
            value.value = static_cast<uint64_t>(v.integer);
            const uint32_t folded = expression_node(
                semantic_kind::constant, value, semantics[m.node].at);
            semantics[folded].value = value.value;
            semantics[folded].evaluation = constness::constant;
            semantics[built].c = folded;
        }
    }
    return result;
}

} // namespace cplusplus
