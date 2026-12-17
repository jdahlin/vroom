/*
 * diagnose-if.cpp: [ext:clang_diagnose_if] (clang Attributes,
 * diagnose_if): "diagnose_if(condition, "message", "error" | "warning")":
 * a function so declared is diagnosed at a call, or at the construction by a
 * constructor so declared, when the condition holds for the call's
 * arguments.  [impl.clang] The condition is analysed where the attribute is
 * written, in a scope where the function's parameters are (as a
 * noexcept-specifier's), and evaluated at each call with the parameters
 * bound to the arguments ([expr.call]/8): a condition that is not a constant
 * expression, or whose analysis fails, diagnoses nothing.  "error" makes
 * the call ill-formed with the message, "warning" is a warning
 * (-Wuser-defined-warnings).
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the string-literal token t is "text" (an ordinary one): its text */
bool SemanticAnalysis::plain_string_token(TokenIndex t, OwnedBuffer &text) const
{
    if (tokens[t].literal != LiteralKind::StringLiteral)
        return false;
    tokens.spelling(t, text.get());
    return text.size() >= 2 && text.data()[0] == '"';
}

AnalysisResult SemanticAnalysis::diagnose_if_attribute(SyntaxRef at,
                                                       SyntaxElement a,
                                                       uint32_t count)
{
    /* name ( expression-list ): condition , message , type */
    if (count != 4 || first_element(a.elements(2)).is_token() ||
        first_element(a.elements(2)).size() != 5 ||
        !first_element(first_element(a.elements(2)).elements(2)).is_token() ||
        !first_element(first_element(a.elements(2)).elements(4)).is_token())
        return AnalysisResult::WellFormed;
    SyntaxElement condition =
        first_element(first_element(a.elements(2)).elements());
    OwnedBuffer message, type;
    if (!plain_string_token(
            first_element(first_element(a.elements(2)).elements(2)).token(),
            message) ||
        !plain_string_token(
            first_element(first_element(a.elements(2)).elements(4)).token(),
            type))
        return AnalysisResult::WellFormed;
    DiagnoseIfCondition d;
    if (type.size() == 7 && !memcmp(type.data(), "\"error\"", 7))
        d.error = true;
    else if (!(type.size() == 9 && !memcmp(type.data(), "\"warning\"", 9)))
        return AnalysisResult::WellFormed;
    d.at = at.first_token();
    d.source = condition;
    d.message = first_element(first_element(a.elements(2)).elements(2)).token();
    pending_diagnose_ifs.append(d);
    return AnalysisResult::WellFormed;
}

/* d's condition analysed in the scope of the parameters of the function e
   (function_parameters), as a trial: false where analysis cannot follow */
bool SemanticAnalysis::analyse_with_parameters(SyntaxRef declaration,
                                               DiagnoseIfCondition &d,
                                               EntityIndex e,
                                               Optional<uint32_t &> chain)
{
    if (names_dependent_entity(d.source.first_token(), d.source.end_token()))
        return false;
    uint32_t independent = independent_errors;
    uint32_t dependent = dependent_errors;
    size_t unsupported_before = unsupported.size();
    ScopedValue in_outer(current_scope);
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        DiagnosticsSuppressed hush(diagnostics);
        open_parameter_scope();
        sema::Scope scope = current_scope;
        ExpressionMeaning m;
        r = expression(d.source, m);
        if (r == AnalysisResult::WellFormed)
            r = contextual_bool(declaration, m);
        if (r == AnalysisResult::WellFormed) {
            d.condition = m.node;
            d.function = e;
            d.first_parameter = diagnose_if_parameters.size();
            for (const ParameterMeaning &p : function_parameters) {
                sema::EntityRef named = entity_ref({});
                if (p.id)
                    named = entity_ref(
                        entity_table.find(scope, tokens.identifier(p.id)));
                diagnose_if_parameters.append(named);
                d.parameter_count++;
            }
        }
        if (r == AnalysisResult::WellFormed && chain) {
            ScopedValue<uint32_t> first(condition_first_parameter,
                                        d.first_parameter);
            ScopedValue<uint32_t> count(condition_parameter_count,
                                        d.parameter_count);
            r = enable_if_condition_added(d.source, chain.value());
        }
    }
    independent_errors = independent;
    dependent_errors = dependent;
    unsupported.resize(unsupported_before);
    return r == AnalysisResult::WellFormed;
}

/* the conditions written in the declaration of the function e, analysed as a
   trial: one analysis cannot follow (a member of the class being defined,
   say) leaves the function undiagnosed, as one that is not a constant
   expression does */
void SemanticAnalysis::diagnose_if_declared(SyntaxRef declaration,
                                            EntityIndex e)
{
    if (!entity_table[e].gnu_flags.has(GnuFlag::DiagnoseIf))
        return;
    OwnedArray<DiagnoseIfCondition> kept;
    for (DiagnoseIfCondition d : pending_diagnose_ifs) {
        if (d.at < declaration.first_token() ||
            d.at >= declaration.end_token()) {
            kept.append(d);
            continue;
        }
        if (analyse_with_parameters(declaration, d, e, none_value))
            diagnose_ifs.append(d);
    }
    pending_diagnose_ifs.clear();
    for (const DiagnoseIfCondition &d : kept)
        pending_diagnose_ifs.append(d);
}

AnalysisResult
SemanticAnalysis::diagnose_if_call(TokenIndex at, EntityIndex f,
                                   const SemanticIndex *arguments, size_t count)
{
    if (!entity_table[f].gnu_flags.has(GnuFlag::DiagnoseIf))
        return AnalysisResult::WellFormed;
    /* by index: evaluating a condition may append to diagnose_ifs */
    size_t scanned = 0;
    while (scanned < diagnose_ifs.size()) {
        size_t current = scanned++;
        const DiagnoseIfCondition d = diagnose_ifs[current];
        if (d.function != f || d.parameter_count > count ||
            condition_with_arguments(
                d.condition, diagnose_if_parameters.data() + d.first_parameter,
                d.parameter_count, arguments) != ConditionAnswer::Holds)
            continue;
        OwnedBuffer text;
        tokens.spelling(d.message, text.get());
        OwnedString &message =
            detail_texts.make(text.data() + 1, text.size() - 2);
        if (d.error)
            return ill_formed_at_token(at, message.c_str(), "impl.clang");
        diagnostics.issue(DiagnosticId::SemaUserWarning, tokens.location(at))
            << message.c_str();
    }
    return AnalysisResult::WellFormed;
}

/* whether condition is constant true where it is written, as a trial: one
   that names a parameter is not */
bool SemanticAnalysis::constant_true_condition(SyntaxRef at,
                                               SyntaxElement condition)
{
    uint32_t independent = independent_errors;
    uint32_t dependent = dependent_errors;
    size_t unsupported_before = unsupported.size();
    bool constant = false, value = false;
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        DiagnosticsSuppressed hush(diagnostics);
        r = bool_constant_expression(at, condition, constant, value);
    }
    independent_errors = independent;
    dependent_errors = dependent;
    unsupported.resize(unsupported_before);
    return r == AnalysisResult::WellFormed && constant && value;
}

/* [ext:gnu_attributes] the deferred conditions written in the declaration
   of the constructor e */
void SemanticAnalysis::enable_if_declared(SyntaxRef declaration,
                                          sema::Function e)
{
    OwnedArray<DiagnoseIfCondition> kept;
    /* the mangling of the deferred conditions, kept where no other
       attribute's came before them */
    uint32_t chain = 0;
    bool analysed = true;
    for (DiagnoseIfCondition d : pending_enable_ifs) {
        if (d.at < declaration.first_token() ||
            d.at >= declaration.end_token()) {
            kept.append(d);
            continue;
        }
        if (!analyse_with_parameters(declaration, d, e, chain)) {
            analysed = false;
            d.condition = {};
            d.function = e;
        }
        enable_ifs_by_call.append(d);
    }
    if (chain && analysed && !entity_table[e].details().enable_if)
        entity_table.set(entity_table[e], &EntityDetails::enable_if, chain);
    pending_enable_ifs.clear();
    for (const DiagnoseIfCondition &d : kept)
        pending_enable_ifs.append(d);
}

/*
 * [ext:gnu_attributes] (clang Attributes, enable_if): "If the condition
 * ... can be constant evaluated with the arguments of the call and is false,
 * the function is removed from the overload set"; one that cannot be constant
 * evaluated removes it too.  The parameters are bound to the arguments
 * converted to their types ([expr.call]/8).
 */
SemanticAnalysis::ConditionAnswer SemanticAnalysis::enable_if_answer(
    SyntaxRef at, EntityIndex f, QualifiedType function,
    const OwnedArray<ExpressionMeaning> &arguments)
{
    ConditionAnswer answer = ConditionAnswer::Holds;
    /* by index: evaluating a condition may append to enable_ifs_by_call */
    size_t scanned = 0;
    while (scanned < enable_ifs_by_call.size()) {
        size_t current = scanned++;
        const DiagnoseIfCondition d = enable_ifs_by_call[current];
        if (d.function != f)
            continue;
        if (!d.condition || d.parameter_count > arguments.size())
            return ConditionAnswer::Unknown;
        uint32_t independent = independent_errors;
        uint32_t dependent = dependent_errors;
        size_t unsupported_before = unsupported.size();
        OwnedArray<SemanticIndex> converted;
        bool followed = true;
        {
            DiagnosticsSuppressed hush(diagnostics);
            for (size_t k = 0; k < d.parameter_count && followed; k++) {
                ExpressionMeaning argument = arguments[k];
                QualifiedType parameter =
                    type_table.parameters(function.unqualified())[k];
                InitializedValue value;
                followed =
                    argument.node &&
                    initialize_with(at, argument, parameter, InitForm::Copy)
                            .into(value) == AnalysisResult::WellFormed &&
                    value.node;
                converted.append(value.node);
            }
        }
        independent_errors = independent;
        dependent_errors = dependent;
        unsupported.resize(unsupported_before);
        if (!followed)
            return ConditionAnswer::Unknown;
        ConditionAnswer one = condition_with_arguments(
            d.condition, diagnose_if_parameters.data() + d.first_parameter,
            d.parameter_count, converted.data());
        if (one == ConditionAnswer::Fails)
            return one;
        if (one == ConditionAnswer::Unknown)
            answer = one;
    }
    return answer;
}

} // namespace cplusplus
