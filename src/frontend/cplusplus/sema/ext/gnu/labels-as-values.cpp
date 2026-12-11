/*
 * labels-as-values.cpp: [ext:gnu_labels_as_values] (GCC manual 6.3,
 * Labels as Values): "You can get the address of a label defined in the
 * current function (or a containing function) with the unary operator
 * '&&'.  The value has type void *."  "To use these values, you need to be
 * able to jump to one.  This is done with the computed goto statement":
 *
 *     unary-expression:
 *         gnu-label-address
 *
 *     gnu-label-address:
 *         && identifier
 *
 *     jump-statement:
 *         gnu-computed-goto
 *
 *     gnu-computed-goto:
 *         goto * expression ;
 *
 * && followed by an identifier is otherwise no expression's beginning.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [ext:gnu_labels_as_values] &&label: a prvalue of type void*.  The label
   is looked up when the function is complete (it may be defined later:
   check_indirect_gotos) */
AnalysisResult SemanticAnalysis::gnu_label_address(SyntaxRef n,
                                                   ExpressionMeaning &m)
{
    if (!function_state.active || n.size() != 2 ||
        !first_element(n.elements(1)).is_identifier())
        return not_supported_because(
            n, "ext.gnu",
            "a label address outside a function body or without a label name");
    GotoRecord g;
    g.name = tokens.identifier(first_element(n.elements(1)).token());
    g.point.scope = current_scope;
    g.point.at = first_element(n.elements()).token();
    g.node = n;
    function_state.label_addresses.append(g);
    QualifiedType pointee = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.pointer_to(pointee), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    const NodeOperands target = {.value = g.name};
    m.node =
        expression_node(SemanticNode::Kind::LabelAddress, m,
                        first_element(n.elements()).token(), 0, 0, 0, &target);
    return AnalysisResult::WellFormed;
}

/* [ext:gnu_labels_as_values] goto * expression ;: the operand is
   implicitly converted to const void*, as clang does (an integer is an
   error) */
AnalysisResult SemanticAnalysis::gnu_computed_goto(SyntaxRef n,
                                                   SemanticIndex &built)
{
    if (!function_state.active || n.size() != 4)
        return not_supported_because(
            n, "ext.gnu",
            "a computed goto outside a function body or of unrecognized form");
    ExpressionMeaning m;
    VTRY(r, expression(first_element(n.elements(2)), m));
    VTRY_SET(r, operand_value(n, m));
    /* clang's rule: goto *&&label is goto label, which may leave a try
       block and destroys what it leaves.  Not in Microsoft's modes, where a
       jump past a variable is a warning for check_indirect_gotos to leave
       unsupported */
    const ImplementationDefinedBehavior &behavior = tokens.files.behavior;
    if (!behavior.microsoft_extensions && !behavior.microsoft_compatibility &&
        m.node && semantics[m.node].kind == SemanticNode::Kind::LabelAddress) {
        GotoRecord direct;
        direct.name =
            static_cast<decltype(direct.name)>(semantics[m.node].value);
        direct.point.scope = current_scope;
        direct.point.at = first_element(n.elements()).token();
        direct.point.region = function_state.jump_region;
        direct.node = n;
        direct.computed_in_handler = function_state.jump_handler;
        function_state.gotos.append(direct);
        /* (op: still no statement of a constexpr function, as clang) */
        const NodeOperands target = {.value = direct.name, .op = 1};
        built = statement_node(SemanticNode::Kind::GotoStatement,
                               first_element(n.elements()).token(), 0, 0, 0, 0,
                               &target);
        return r;
    }
    QualifiedType pointee = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_const);
    QualifiedType target =
        QualifiedType::make(type_table.pointer_to(pointee), cv_none);
    VTRY_SET(r, implicit_conversion(n, m, target, false));
    GotoRecord g;
    g.point.scope = current_scope;
    g.point.at = first_element(n.elements()).token();
    g.point.region = function_state.jump_region;
    g.node = n;
    function_state.indirect_gotos.append(g);
    built = statement_node(SemanticNode::Kind::IndirectGotoStatement,
                           first_element(n.elements()).token(), m.node);
    return r;
}

/* [ext:gnu_labels_as_values] at the end of a function: each &&label names a
   label of the function, and a computed goto may reach any of them, so
   none may be in the scope of an initialized variable the goto is not in
   (clang's "cannot jump from this indirect goto statement to one of its
   possible targets": [stmt.dcl]/3).  A computed goto with no label address
   taken has no target (clang's err_indirect_goto_without_addrlabel) */
AnalysisResult SemanticAnalysis::check_indirect_gotos()
{
    AnalysisResult result = AnalysisResult::WellFormed;
    for (const GotoRecord &a : function_state.label_addresses) {
        bool found = false;
        for (const LabelRecord &l : function_state.labels)
            if (l.name == a.name)
                found = true;
        if (!found)
            result = worse(result, ill_formed(a.node,
                                              "the identifier shall be a label "
                                              "located in the current function",
                                              "stmt.goto"));
    }
    if (function_state.indirect_gotos.empty())
        return result;
    if (function_state.label_addresses.empty())
        return worse(result, ill_formed(function_state.indirect_gotos[0].node,
                                        "indirect goto in a function with no "
                                        "address-of-label expressions",
                                        "ext.gnu"));
    for (const GotoRecord &g : function_state.indirect_gotos)
        for (const GotoRecord &a : function_state.label_addresses) {
            Optional<const LabelRecord &> target;
            for (const LabelRecord &l : function_state.labels)
                if (l.name == a.name && !target)
                    target = l;
            if (!target)
                continue;
            if (!target.value().analysed) {
                result = worse(
                    result,
                    not_supported_because(
                        g.node, "stmt.dcl",
                        "a computed goto to a label that was not analysed"));
                continue;
            }
            /* a computed goto runs no handler's end and enters no handler:
               it stays in its try block or handler (clang's "jump exits
               catch block") */
            if (target.value().point.region != g.point.region) {
                result = worse(
                    result,
                    ill_formed(g.node,
                               "a computed goto shall not leave or enter a try "
                               "block or a handler",
                               "ext.gnu"));
                break;
            }
            bool exits = false;
            for (const JumpPoint &v : function_state.destroyed)
                if (in_scope(v, g.point) && !in_scope(v, target.value().point))
                    exits = true;
            if (exits) {
                result = worse(
                    result,
                    ill_formed(g.node,
                               "a computed goto shall not leave the scope of "
                               "a variable with a non-trivial destructor",
                               "stmt.dcl"));
                break;
            }
            if (jump_bypasses(g.point, target.value().point)) {
                /* Microsoft's modes make the jump past a trivially
                   initialized variable a warning, which analysis does
                   not tell apart */
                const ImplementationDefinedBehavior &b = tokens.files.behavior;
                if (b.microsoft_extensions || b.microsoft_compatibility) {
                    result =
                        worse(result, not_supported_because(
                                          g.node, "stmt.dcl",
                                          "a computed goto past a variable's "
                                          "declaration in Microsoft mode"));
                    break;
                }
                result = worse(
                    result,
                    ill_formed(g.node,
                               "it is possible to transfer into a block, but "
                               "not in a way that bypasses declarations with "
                               "initialization",
                               "stmt.dcl"));
                break;
            }
        }
    return result;
}

} // namespace cplusplus
