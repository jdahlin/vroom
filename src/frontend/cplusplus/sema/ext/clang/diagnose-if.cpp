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
bool semantic_analysis::plain_string_token(token_index t,
                                           owned_buffer &text) const
{
    if (tokens[t].literal != literal_kind::string_literal)
        return false;
    tokens.spelling(t, text.get());
    return text.size() >= 2 && text.data()[0] == '"';
}

analysis_result semantic_analysis::diagnose_if_attribute(SyntaxRef at,
                                                         SyntaxElement a,
                                                         uint32_t count)
{
    /* name ( expression-list ): condition , message , type */
    if (count != 4 || a[2].is_token() || a[2].size() != 5 ||
        !a[2][2].is_token() || !a[2][4].is_token())
        return analysis_result::well_formed;
    SyntaxElement condition = a[2][0];
    owned_buffer message, type;
    if (!plain_string_token(a[2][2].token(), message) ||
        !plain_string_token(a[2][4].token(), type))
        return analysis_result::well_formed;
    diagnose_if_condition d;
    if (type.size() == 7 && !memcmp(type.data(), "\"error\"", 7))
        d.error = true;
    else if (!(type.size() == 9 && !memcmp(type.data(), "\"warning\"", 9)))
        return analysis_result::well_formed;
    d.at = at.first_token();
    d.source = condition;
    d.message = a[2][2].token();
    pending_diagnose_ifs.append(d);
    return analysis_result::well_formed;
}

/* d's condition analysed in the scope of the parameters of the function e
   (function_parameters), as a trial: false where analysis cannot follow */
bool semantic_analysis::analyse_with_parameters(SyntaxRef declaration,
                                                diagnose_if_condition &d,
                                                entity_index e,
                                                optional<uint32_t &> chain)
{
    if (names_dependent_entity(d.source.first_token(), d.source.end_token()))
        return false;
    uint32_t independent = independent_errors;
    uint32_t dependent = dependent_errors;
    size_t unsupported_before = unsupported.size();
    scoped_value in_outer(current_scope);
    analysis_result r = analysis_result::well_formed;
    {
        diagnostics_suppressed hush(diagnostics);
        open_parameter_scope();
        entity_index scope = current_scope;
        expression_meaning m;
        r = expression(d.source, m);
        if (r == analysis_result::well_formed)
            r = contextual_bool(declaration, m);
        if (r == analysis_result::well_formed) {
            d.condition = m.node;
            d.function = e;
            d.first_parameter =
                static_cast<uint32_t>(diagnose_if_parameters.size());
            for (const parameter_meaning &p : function_parameters) {
                entity_index named = 0;
                if (p.id)
                    named = entity_table.find(scope, tokens.identifier(p.id));
                diagnose_if_parameters.append(named);
                d.parameter_count++;
            }
        }
        if (r == analysis_result::well_formed && chain) {
            scoped_value<uint32_t> first(condition_first_parameter,
                                         d.first_parameter);
            scoped_value<uint32_t> count(condition_parameter_count,
                                         d.parameter_count);
            r = enable_if_condition_added(d.source, chain.value());
        }
    }
    independent_errors = independent;
    dependent_errors = dependent;
    unsupported.resize(unsupported_before);
    return r == analysis_result::well_formed;
}

/* the conditions written in the declaration of the function e, analysed as a
   trial: one analysis cannot follow (a member of the class being defined,
   say) leaves the function undiagnosed, as one that is not a constant
   expression does */
void semantic_analysis::diagnose_if_declared(SyntaxRef declaration,
                                             entity_index e)
{
    if (!entity_table[e].gnu_flags.has(GnuFlag::diagnose_if))
        return;
    owned_array<diagnose_if_condition> kept;
    for (diagnose_if_condition d : pending_diagnose_ifs) {
        if (d.at < declaration.first_token() ||
            d.at >= declaration.end_token()) {
            kept.append(d);
            continue;
        }
        if (analyse_with_parameters(declaration, d, e, none_value))
            diagnose_ifs.append(d);
    }
    pending_diagnose_ifs.clear();
    for (const diagnose_if_condition &d : kept)
        pending_diagnose_ifs.append(d);
}

analysis_result semantic_analysis::diagnose_if_call(token_index at,
                                                    entity_index f,
                                                    const uint32_t *arguments,
                                                    size_t count)
{
    if (!entity_table[f].gnu_flags.has(GnuFlag::diagnose_if))
        return analysis_result::well_formed;
    /* by index: evaluating a condition may append to diagnose_ifs */
    for (size_t i = 0; i < diagnose_ifs.size(); i++) {
        const diagnose_if_condition d = diagnose_ifs[i];
        if (d.function != f || d.parameter_count > count ||
            condition_with_arguments(
                d.condition, diagnose_if_parameters.data() + d.first_parameter,
                d.parameter_count, arguments) != ConditionAnswer::holds)
            continue;
        owned_buffer text;
        tokens.spelling(d.message, text.get());
        owned_string &message =
            detail_texts.make(text.data() + 1, text.size() - 2);
        if (d.error)
            return ill_formed_at_token(at, message.c_str(), "impl.clang");
        diagnostics.issue(diagnostic_id::sema_user_warning, tokens.location(at))
            << message.c_str();
    }
    return analysis_result::well_formed;
}

/* whether condition is constant true where it is written, as a trial: one
   that names a parameter is not */
bool semantic_analysis::constant_true_condition(SyntaxRef at,
                                                SyntaxElement condition)
{
    uint32_t independent = independent_errors;
    uint32_t dependent = dependent_errors;
    size_t unsupported_before = unsupported.size();
    bool constant = false, value = false;
    analysis_result r = analysis_result::well_formed;
    {
        diagnostics_suppressed hush(diagnostics);
        r = bool_constant_expression(at, condition, constant, value);
    }
    independent_errors = independent;
    dependent_errors = dependent;
    unsupported.resize(unsupported_before);
    return r == analysis_result::well_formed && constant && value;
}

/* [ext:gnu_attributes] the deferred conditions written in the declaration
   of the constructor e */
void semantic_analysis::enable_if_declared(SyntaxRef declaration,
                                           entity_index e)
{
    owned_array<diagnose_if_condition> kept;
    /* the mangling of the deferred conditions, kept where no other
       attribute's came before them */
    uint32_t chain = 0;
    bool analysed = true;
    for (diagnose_if_condition d : pending_enable_ifs) {
        if (d.at < declaration.first_token() ||
            d.at >= declaration.end_token()) {
            kept.append(d);
            continue;
        }
        if (!analyse_with_parameters(declaration, d, e, chain)) {
            analysed = false;
            d.condition = 0;
            d.function = e;
        }
        enable_ifs_by_call.append(d);
    }
    if (chain && analysed && !entity_table[e].details().enable_if)
        entity_table.set(entity_table[e], &entity_details::enable_if, chain);
    pending_enable_ifs.clear();
    for (const diagnose_if_condition &d : kept)
        pending_enable_ifs.append(d);
}

/*
 * [ext:gnu_attributes] (clang Attributes, enable_if): "If the condition
 * ... can be constant evaluated with the arguments of the call and is false,
 * the function is removed from the overload set"; one that cannot be constant
 * evaluated removes it too.  The parameters are bound to the arguments
 * converted to their types ([expr.call]/8).
 */
semantic_analysis::ConditionAnswer semantic_analysis::enable_if_answer(
    SyntaxRef at, entity_index f, qualified_type function,
    const owned_array<expression_meaning> &arguments)
{
    ConditionAnswer answer = ConditionAnswer::holds;
    /* by index: evaluating a condition may append to enable_ifs_by_call */
    for (size_t i = 0; i < enable_ifs_by_call.size(); i++) {
        const diagnose_if_condition d = enable_ifs_by_call[i];
        if (d.function != f)
            continue;
        if (!d.condition || d.parameter_count > arguments.size())
            return ConditionAnswer::unknown;
        uint32_t independent = independent_errors;
        uint32_t dependent = dependent_errors;
        size_t unsupported_before = unsupported.size();
        owned_array<uint32_t> converted;
        bool followed = true;
        {
            diagnostics_suppressed hush(diagnostics);
            for (size_t k = 0; k < d.parameter_count && followed; k++) {
                expression_meaning argument = arguments[k];
                qualified_type parameter =
                    type_table.parameters(function.unqualified())[k];
                initialized_value value;
                followed =
                    argument.node &&
                    initialize_with(at, argument, parameter, InitForm::copy)
                            .into(value) == analysis_result::well_formed &&
                    value.node;
                converted.append(value.node);
            }
        }
        independent_errors = independent;
        dependent_errors = dependent;
        unsupported.resize(unsupported_before);
        if (!followed)
            return ConditionAnswer::unknown;
        ConditionAnswer one = condition_with_arguments(
            d.condition, diagnose_if_parameters.data() + d.first_parameter,
            d.parameter_count, converted.data());
        if (one == ConditionAnswer::fails)
            return one;
        if (one == ConditionAnswer::unknown)
            answer = one;
    }
    return answer;
}

} // namespace cplusplus
