/* [stmt.select], [stmt.if], [stmt.switch] Selection statements. */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/* One selection owns its init-statement, converted condition and branches.
   Keep the partial tree on failure so later diagnostics can still use it. */
class SemanticAnalysis::Selection
{
    using Form = SelectionParts::Form;
    using Kind = SemanticNode::Kind;
    using Branch = IfBranch;
    enum class Context : uint8_t { Ordinary, Immediate, Discarded };

  public:
    Selection(SemanticAnalysis &analysis, const SelectionParts &syntax,
              TokenIndex keyword)
        : sema(analysis), parts(syntax), at(keyword)
    {
    }

    AnalysisResult analyze(SemanticIndex &built)
    {
        {
            ScopedValue outer(sema.current_scope);
            analyze_selection();
        }
        built = build();
        return result;
    }

  private:
    /* [stmt.if]/3, [stmt.switch]/7: the init-statement and condition
       share a scope. [stmt.select]/2 gives each substatement its own. */
    void analyze_selection()
    {
        if (parts.is_consteval()) {
            analyze_arms();
            return;
        }

        if (parts.needs_scope())
            scope = sema.declared_or_none(sema.open_scope({}, false));
        if (parts.init) {
            ScopedValue unclaimable(sema.declarations_claimable, false);
            result = sema.statement(parts.init, init);
        }
        if (parts.form == Form::Switch) {
            analyze_condition(ConditionUse::Switch);
            switch_statement();
            return;
        }
        analyze_condition(ConditionUse::Boolean);
        if (parts.form == Form::ConstexprIf)
            constexpr_if();
        else
            analyze_arms();
    }

    void analyze_condition(ConditionUse use)
    {
        const auto status = sema.condition(parts.condition, use, condition);
        result = worse(result, status);
        condition_valid = status == AnalysisResult::WellFormed;
    }

    /* [stmt.if]/2: only a known condition can discard a substatement. */
    void constexpr_if()
    {
        if (condition_valid)
            selected = constant_condition();
        /* On refusal, avoid deducing from a potentially discarded return
           or instantiating a branch whose errors would hide the refusal. */
        if (result == AnalysisResult::Unsupported &&
            (sema.function_state.deducing ||
             (!selected && sema.instantiation_depth)))
            return;

        analyze_arms();
    }

    Optional<Branch> constant_condition()
    {
        ExpressionMeaning value = condition;
        if (parts.declares_condition()) {
            value.node = sema.condition_value(condition.node);
            value.entity = {};
            value.evaluation = Constness::Unknown;
        }
        const SyntaxRef written = sema.node_of(parts.condition);
        bool constant = false;
        result =
            worse(result, sema.constant_expression(written, value, constant));
        if (!constant) {
            if (result == AnalysisResult::WellFormed)
                result = sema.ill_formed(
                    written,
                    "the condition of if constexpr shall be a "
                    "contextually converted constant expression "
                    "of type bool",
                    "stmt.if");
            return {};
        }
        if (parts.declares_condition() && result == AnalysisResult::WellFormed)
            condition.node =
                sema.fold_declared_condition(condition.node, value);
        return branch_for(value.value);
    }

    void analyze_arms()
    {
        body = substatement(parts.body, context_of(Branch::First));
        otherwise = substatement(parts.otherwise, context_of(Branch::Second));
    }

    /* [ext:clang_later_edition_features] P1938R3: the arm taken during
       manifest constant evaluation adds an immediate function context. */
    Context context_of(Branch branch) const
    {
        if ((parts.form == Form::ConstevalIf && branch == Branch::First) ||
            (parts.form == Form::NegatedConstevalIf &&
             branch == Branch::Second))
            return Context::Immediate;
        if (selected && *selected != branch)
            return Context::Discarded;
        return Context::Ordinary;
    }

    SemanticIndex substatement(SyntaxElement syntax, Context context)
    {
        if (!syntax)
            return {};
        SemanticIndex node = {};
        if (context == Context::Discarded) {
            /* [stmt.if]/2: a discarded statement is present but is not
               instantiated. Outside a template it is still checked. */
            node =
                sema.statement_node(Kind::NullStatement, syntax.first_token());
            if (sema.instantiation_depth)
                return node;
            ScopedValue unused(sema.unevaluated, sema.unevaluated + 1);
            ScopedValue skipped(sema.function_state.discarded, true);
            SemanticIndex ignored = {};
            result = worse(result, sema.substatement(syntax, scope, ignored));
            return node;
        }
        ScopedValue immediate(sema.consteval_branch,
                              sema.consteval_branch ||
                                  context == Context::Immediate);
        result = worse(result, sema.substatement(syntax, scope, node));
        return node;
    }

    /* [stmt.switch]/2-4: case values and default belong to the innermost
       switch. Save the boundary by value across recursive analysis. */
    void switch_statement()
    {
        SwitchRecord sw;
        if (condition_valid) {
            sw.type = sema.fundamental_of(condition.type);
            sw.enumeration = sema.switched_enumeration;
        }
        sw.point.scope = sema.current_scope;
        sw.point.at = parts.close;
        auto &function = sema.function_state;
        sw.first_value = function.case_values.size();
        function.switches.append(sw);
        ScopedValue breakable(function.breakable, function.breakable + 1);
        body = substatement(parts.body, Context::Ordinary);
        function.case_values.resize(sw.first_value);
        function.switches.resize(function.switches.size() - 1);
    }

    /* [impl.clang] Only emission uses this fold. The evaluator still
       needs the original condition for is_constant_evaluated(). */
    Optional<uint64_t> runtime_constant() const
    {
        ConstantValue value;
        if (result == AnalysisResult::WellFormed &&
            sema.evaluate_value(sema.condition_value(condition.node), value,
                                false) == Constness::Constant &&
            value.kind == ConstantValue::Kind::Integer)
            return static_cast<uint64_t>(value.integer);
        return {};
    }

    SemanticIndex build() const
    {
        if (parts.form == Form::ConstevalIf)
            return sema.consteval_if_node(at, body, otherwise);
        if (parts.form == Form::NegatedConstevalIf)
            return sema.consteval_if_node(at, otherwise, body);

        const SelectionNodes nodes{.init = init,
                                   .condition = condition,
                                   .body = body,
                                   .otherwise = otherwise};
        if (parts.form == Form::Switch)
            return sema.switch_node(at, nodes, runtime_constant());

        /* A declaration must run even when its condition is known. */
        if (parts.declares_condition() || result != AnalysisResult::WellFormed)
            return sema.if_node(at, nodes, {});
        if (parts.form == Form::ConstexprIf)
            return sema.if_node(at, nodes, selected);
        Optional<Branch> folded;
        if (auto value = runtime_constant())
            folded = branch_for(*value);
        return sema.if_node(at, nodes, folded);
    }

    static Branch branch_for(uint64_t value)
    {
        if (value)
            return Branch::First;
        return Branch::Second;
    }

    SemanticAnalysis &sema;
    const SelectionParts &parts;
    const TokenIndex at;
    Optional<sema::Declared> scope;
    AnalysisResult result = AnalysisResult::WellFormed;
    SemanticIndex init, body, otherwise;
    ExpressionMeaning condition;
    bool condition_valid = false;
    Optional<Branch> selected;
};

AnalysisResult SemanticAnalysis::selection_statement(SelectionStatement n,
                                                     SemanticIndex &built)
{
    const auto parts = selection_parts_of(n);
    if (!parts.body)
        return not_supported_because(
            n, "stmt.select", "a selection statement of unexpected shape");
    return Selection(*this, parts, n.first_token()).analyze(built);
}

} // namespace cplusplus
