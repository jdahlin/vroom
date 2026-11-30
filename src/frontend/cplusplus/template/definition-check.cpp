/*
 * definition-check.cpp: a template's definition checked where it is
 * written, before any instantiation ([temp.res]/6, /8).
 *
 * [temp.res.general]/6: "The validity of a template may be checked prior
 * to any instantiation."  /8: "The program is ill-formed, no diagnostic
 * required, if ... a hypothetical instantiation of a template immediately
 * following its definition would be ill-formed due to a construct that
 * does not depend on a template parameter".  The analysis analyses a
 * template's body per specialization (instantiate, sema/instantiation.cpp),
 * so a template nobody uses was never checked; [impl.clang] clang
 * diagnoses such constructs at the definition, with the template's
 * parameters as dependent values, and so does this pass.
 *
 * The pass walks the definition's syntax once and applies rules, each a
 * construct whose meaning no template argument can change: it diagnoses
 * only what clang diagnoses for every argument, and leaves anything else
 * (anything a name of a type parameter, a dependent base or a local class
 * could change) to the instantiation.  Each rule is its own function;
 * definition_checks says where they apply.
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [temp.param]/8: "An id-expression naming a non-type template-parameter
 * of class type T denotes a static storage duration object of type
 * const T ...  Otherwise, a non-type template-parameter is a prvalue"
 * (with [expr.prim.id.unqual]/3 for one of reference type, an lvalue).  A
 * prvalue of scalar type is not modifiable ([expr.post.incr]/1,
 * [expr.pre.incr]/1, [expr.ass]/1: "All require a modifiable lvalue as
 * their left operand"), has no address ([expr.unary.op]/3: "The operand of
 * the unary & operator shall be an lvalue"), and binds to no non-const
 * lvalue reference ([dcl.init.ref]/5.2: the reference "shall be an lvalue
 * reference to a non-volatile const type").  Whether a parameter's type is
 * scalar does not depend on an argument unless it names another
 * parameter (T t, auto a), which value_parameters leaves out.
 */
void semantic_analysis::nontype_parameter_value_uses(
    SyntaxRef body, const owned_array<uint32_t> &names)
{
    auto names_parameter = [&](SyntaxElement x) {
        if (!x.is_token() || tokens[x.token()].kind != token_kind::identifier)
            return false;
        uint32_t name = tokens.identifier(x.token());
        for (uint32_t n : names)
            if (n == name)
                return true;
        return false;
    };
    auto modifies = [](SyntaxElement op) {
        return op.is(preprocessing_op_or_punc::PLUS_PLUS,
                     preprocessing_op_or_punc::MINUS_MINUS);
    };
    auto assigns = [](SyntaxElement op) {
        return op.is(preprocessing_op_or_punc::EQUAL,
                     preprocessing_op_or_punc::PLUS_EQUAL,
                     preprocessing_op_or_punc::MINUS_EQUAL,
                     preprocessing_op_or_punc::STAR_EQUAL,
                     preprocessing_op_or_punc::SLASH_EQUAL,
                     preprocessing_op_or_punc::PERCENT_EQUAL,
                     preprocessing_op_or_punc::CARET_EQUAL,
                     preprocessing_op_or_punc::AMPERSAND_EQUAL,
                     preprocessing_op_or_punc::BAR_EQUAL,
                     preprocessing_op_or_punc::LESS_LESS_EQUAL,
                     preprocessing_op_or_punc::GREATER_GREATER_EQUAL);
    };
    /* T& r = i: a decl-specifier-seq of keywords only (no typedef-name,
       which may name a const type), none of them const */
    auto non_const_keywords = [&](SyntaxRef specifiers) {
        if (!specifiers.is(syntax_kind::decl_specifier_seq) ||
            !specifiers.size())
            return false;
        for (SyntaxElement s : specifiers.elements())
            if (!s.is_token() ||
                tokens[s.token()].kind != token_kind::keyword ||
                is_keyword(s, standard_keyword::const_))
                return false;
        return true;
    };
    auto binds_reference = [&](SyntaxRef specifiers, SyntaxRef d) {
        if (!d.is(syntax_kind::init_declarator) || d.size() != 2)
            return;
        SyntaxRef declarator = d[0];
        SyntaxRef init = d[1];
        if (!declarator.is(syntax_kind::ptr_declarator) ||
            declarator.size() != 2 ||
            !declarator[0].is(syntax_kind::ptr_operator) ||
            SyntaxRef(declarator[0]).size() != 1 ||
            !SyntaxRef(declarator[0])[0].is(
                preprocessing_op_or_punc::AMPERSAND) ||
            !init.is(syntax_kind::brace_or_equal_initializer) ||
            init.size() != 2 || !init[0].is(preprocessing_op_or_punc::EQUAL) ||
            !names_parameter(init[1]) || !non_const_keywords(specifiers))
            return;
        (void)recovered_error_at(
            init[1].token(),
            "a non-const lvalue reference cannot bind to a non-type "
            "template-parameter, a prvalue",
            "temp.param");
    };
    /* the nodes under body, without recursion (a tree is as deep as its
       source is nested); a local class's members may hide the name
       ([class.member.lookup]), so its body is left out */
    owned_array<SyntaxRef> work;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(syntax_kind::class_specifier))
            continue;
        if (n.is(syntax_kind::postfix_expression) && n.size() == 2 &&
            names_parameter(n[0]) && modifies(n[1]))
            (void)recovered_error_at(n[0].token(),
                                     "the operand of a postfix increment or "
                                     "decrement is a modifiable lvalue, not a "
                                     "non-type template-parameter",
                                     "temp.param");
        else if (n.is(syntax_kind::unary_expression) && n.size() == 2 &&
                 names_parameter(n[1]) && modifies(n[0]))
            (void)recovered_error_at(n[1].token(),
                                     "the operand of a prefix increment or "
                                     "decrement is a modifiable lvalue, not a "
                                     "non-type template-parameter",
                                     "temp.param");
        else if (n.is(syntax_kind::unary_expression) && n.size() == 2 &&
                 names_parameter(n[1]) &&
                 n[0].is(preprocessing_op_or_punc::AMPERSAND))
            (void)recovered_error_at(n[1].token(),
                                     "the operand of the unary & operator is "
                                     "an lvalue, not a non-type "
                                     "template-parameter of non-reference "
                                     "type",
                                     "temp.param");
        else if (n.is(syntax_kind::assignment_expression) && n.size() == 3 &&
                 names_parameter(n[0]) && assigns(n[1]))
            (void)recovered_error_at(n[0].token(),
                                     "the left operand of an assignment is a "
                                     "modifiable lvalue, not a non-type "
                                     "template-parameter",
                                     "temp.param");
        else if (n.is(syntax_kind::simple_declaration) && n.size() == 3) {
            SyntaxRef specifiers = n[0];
            SyntaxRef list = n[1];
            if (list.is(syntax_kind::init_declarator_list))
                for (SyntaxElement d : list.elements())
                    binds_reference(specifiers, d);
            else
                binds_reference(specifiers, list);
        }
        /* (pushed last to first: the source's order popped) */
        for (uint32_t i = n.size(); i > 0; i--)
            if (!n[i - 1].is_token())
                work.append(n[i - 1]);
    }
}

/*
 * The checks of one template's definition: a function template's at
 * namespace scope, its parameters first_parameter .. + count of
 * template_parameter_entities.  [temp.local]/6: "The name of a
 * template-parameter shall not be bound to any entity in its scope" (clang:
 * "declaration of 'i' shadows template parameter"), so outside a local
 * class every unqualified use of the name in the body names the parameter.
 */
void semantic_analysis::definition_checks(SyntaxRef body,
                                          uint32_t first_parameter,
                                          uint32_t count)
{
    if (instantiation_depth || substituting || !body)
        return;
    owned_array<uint32_t> value_parameters;
    for (uint32_t i = 0; i < count; i++) {
        if (template_parameter_is_pack(first_parameter + i))
            continue;
        entity_index p = template_parameter_entities[first_parameter + i];
        if (!p || entity_table[p].kind != entity_kind::none)
            continue;
        switch (type_table[entity_table[p].type.unqualified()].kind) {
        case type_kind::fundamental:
        case type_kind::pointer:
        case type_kind::enumeration:
        case type_kind::pointer_to_member:
            value_parameters.append(entity_table[p].name);
            break;
        default:
            break;
        }
    }
    if (!value_parameters.empty())
        nontype_parameter_value_uses(body, value_parameters);
}

} // namespace cplusplus
