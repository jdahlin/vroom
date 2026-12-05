/*
 * definition-check.cpp: a template's definition checked where it is
 * written, before any instantiation ([temp.res]/8).
 *
 * [temp.res]/8: "The validity of a template may be checked prior to any
 * instantiation. ... The program is ill-formed, no diagnostic required,
 * if ... a hypothetical instantiation of a template immediately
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
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [temp.param]/8: "An id-expression naming a non-type template-parameter
 * of class type T denotes a static storage duration object of type
 * const T ...  Otherwise, a non-type template-parameter is a prvalue"
 * (with [temp.param]/8 for one of reference type, an lvalue).  A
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
 * The function parameters of a definition whose type is a type
 * template-parameter of the template, cv-qualified, behind pointers or
 * references (T* p, const T& q): an expression naming one is type-dependent
 * ([temp.dep.expr]/3).  Only these simple forms; a parameter whose name a
 * declaration in the body may reuse (a nested block's) is left out.
 */
void semantic_analysis::dependent_function_parameters(
    SyntaxRef declarator, SyntaxRef body,
    const owned_array<uint32_t> &type_parameters,
    owned_array<uint32_t> &names) const
{
    auto is_type_parameter = [&](SyntaxElement x) {
        if (!x.is_token() || tokens[x.token()].kind != token_kind::identifier)
            return false;
        uint32_t name = tokens.identifier(x.token());
        for (uint32_t n : type_parameters)
            if (n == name)
                return true;
        return false;
    };
    /* the function's own parameters-and-qualifiers: through the
       ptr-declarators to the noptr-declarator of the declarator-id */
    SyntaxRef d = declarator;
    while (d && d.is(syntax_kind::ptr_declarator, syntax_kind::declarator) &&
           d.size()) {
        if (d.is(syntax_kind::ptr_declarator))
            d = d[d.size() - 1];
        else
            d = d[0];
    }
    if (!d || !d.is(syntax_kind::noptr_declarator) || d.size() != 2 ||
        !d[1].is(syntax_kind::parameters_and_qualifiers))
        return;
    owned_array<SyntaxRef> parameters;
    for (SyntaxElement c : SyntaxRef(d[1]).elements()) {
        if (c.is(syntax_kind::parameter_declaration))
            parameters.append(c);
        else if (c.is(syntax_kind::parameter_declaration_list,
                      syntax_kind::parameter_declaration_clause))
            for (SyntaxElement p : SyntaxRef(c).elements())
                if (p.is(syntax_kind::parameter_declaration))
                    parameters.append(p);
    }
    for (SyntaxRef p : parameters) {
        if (p.size() != 2 || !p[0].is(syntax_kind::decl_specifier_seq))
            continue;
        /* the type: cv-qualifiers and one type template-parameter */
        uint32_t named = 0;
        bool simple = true;
        for (SyntaxElement x : SyntaxRef(p[0]).elements())
            if (is_type_parameter(x))
                named++;
            else if (!is_keyword(x, standard_keyword::const_) &&
                     !is_keyword(x, standard_keyword::volatile_))
                simple = false;
        if (!simple || named != 1)
            continue;
        /* the declarator: ptr-operators of *, & or && and cv-qualifiers,
           then the declarator-id */
        SyntaxElement id = p[1];
        if (p[1].is(syntax_kind::ptr_declarator)) {
            SyntaxRef pd = p[1];
            id = pd[pd.size() - 1];
            for (uint32_t i = 0; i + 1 < pd.size(); i++) {
                if (!pd[i].is(syntax_kind::ptr_operator)) {
                    simple = false;
                    break;
                }
                for (SyntaxElement t : SyntaxRef(pd[i]).elements())
                    if (!t.is(preprocessing_op_or_punc::STAR,
                              preprocessing_op_or_punc::AMPERSAND,
                              preprocessing_op_or_punc::AMPERSAND_AMPERSAND) &&
                        !is_keyword(t, standard_keyword::const_) &&
                        !is_keyword(t, standard_keyword::volatile_))
                        simple = false;
            }
        }
        if (!simple || !id.is_token() ||
            tokens[id.token()].kind != token_kind::identifier)
            continue;
        uint32_t name = tokens.identifier(id.token());
        if (!may_declare(body, name))
            names.append(name);
    }
}

/*
 * Whether a declaration in body may declare name: an identifier of the
 * name where a declarator-id or another declaring name goes, or one in a
 * part the parser kept as tokens after a token a declaration's name may
 * follow (a type's name or keyword, *, &, a parenthesis).
 */
bool semantic_analysis::may_declare(SyntaxRef body, uint32_t name) const
{
    auto is_name = [&](token_index t) {
        return tokens[t].kind == token_kind::identifier &&
               tokens.identifier(t) == name;
    };
    owned_array<SyntaxRef> work;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(syntax_kind::unparsed)) {
            for (token_index t = n.first_token() + 1; t < n.end_token(); t++) {
                if (!is_name(t))
                    continue;
                token_index before = t - 1;
                SyntaxElement b = SyntaxElement::from_token(before);
                if (b.is(preprocessing_op_or_punc::STAR,
                         preprocessing_op_or_punc::AMPERSAND,
                         preprocessing_op_or_punc::AMPERSAND_AMPERSAND,
                         preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
                    tokens[before].kind == token_kind::identifier ||
                    tokens[before].kind == token_kind::keyword)
                    return true;
            }
            continue;
        }
        bool declaring =
            n.is(syntax_kind::simple_declaration, syntax_kind::init_declarator,
                 syntax_kind::init_declarator_list, syntax_kind::ptr_declarator,
                 syntax_kind::noptr_declarator, syntax_kind::declarator,
                 syntax_kind::identifier_list, syntax_kind::condition,
                 syntax_kind::for_range_declaration,
                 syntax_kind::parameter_declaration,
                 syntax_kind::exception_declaration, syntax_kind::init_capture,
                 syntax_kind::alias_declaration,
                 syntax_kind::namespace_alias_definition,
                 syntax_kind::using_declarator, syntax_kind::type_parameter,
                 syntax_kind::enumerator);
        for (SyntaxElement c : n.elements()) {
            if (!c.is_token())
                work.append(c);
            else if (declaring && is_name(c.token()))
                return true;
        }
    }
    return false;
}

/*
 * [temp.names]/4: "A < is interpreted as the delimiter of a
 * template-argument-list if it follows a name that is not a
 * conversion-function-id and ... that is an unqualified name for which
 * name lookup either finds one or more functions or finds nothing"; the
 * name of a member of an unknown specialization takes the keyword
 * template (/4's example: p->alloc<200>() with p of dependent type, "<
 * means less than", as T::adjust<100>()).  Read as less-than, X < A > ()
 * is ill-formed: () is no expression.  [impl.clang] clang reports "missing
 * 'template' keyword prior to dependent template name" for each, for a
 * member of a dependent object expression however lookup in the context
 * finds the name, so the rule is the tokens' (the parser may have read a
 * template-id, or kept them as tokens): an object that is a parameter of
 * dependent type (dependent_function_parameters) or a
 * nested-name-specifier that is a type template-parameter, then ->, . or
 * ::, an identifier, a < whose > at the same depth is followed by ( ).
 */
void semantic_analysis::dependent_template_name_without_template(
    SyntaxRef body, const owned_array<uint32_t> &objects,
    const owned_array<uint32_t> &type_parameters)
{
    auto is = [&](token_index t, preprocessing_op_or_punc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    auto in = [](uint32_t name, const owned_array<uint32_t> &names) {
        for (uint32_t n : names)
            if (n == name)
                return true;
        return false;
    };
    token_index first = body.first_token();
    token_index end = body.end_token();
    /* the local classes' tokens, whose members may be other names */
    owned_array<SyntaxRef> work;
    owned_array<SyntaxRef> classes;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(syntax_kind::class_specifier)) {
            classes.append(n);
            continue;
        }
        for (SyntaxElement c : n.elements())
            if (!c.is_token())
                work.append(c);
    }
    auto in_class = [&](token_index t) {
        for (SyntaxRef c : classes)
            if (t >= c.first_token() && t < c.end_token())
                return true;
        return false;
    };
    for (token_index t = first + 1; t + 4 < end; t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        token_index access = t + 1;
        bool object =
            in(name, objects) && (is(access, preprocessing_op_or_punc::ARROW) ||
                                  is(access, preprocessing_op_or_punc::DOT));
        bool qualifier = in(name, type_parameters) &&
                         is(access, preprocessing_op_or_punc::COLON_COLON);
        if (!object && !qualifier)
            continue;
        /* the name itself a primary expression or the first name of the
           nested-name-specifier (not typename T::x<1>, a type) */
        token_index before = t - 1;
        if (is(before, preprocessing_op_or_punc::DOT) ||
            is(before, preprocessing_op_or_punc::ARROW) ||
            is(before, preprocessing_op_or_punc::COLON_COLON) ||
            (tokens[before].kind == token_kind::keyword &&
             syntax_parser.keyword_of(tokens[before]) ==
                 standard_keyword::typename_))
            continue;
        token_index member = t + 2;
        if (tokens[member].kind != token_kind::identifier ||
            !is(member + 1, preprocessing_op_or_punc::LESS) || in_class(t))
            continue;
        /* the > that closes the <, outside parentheses and brackets */
        int angles = 1, brackets = 0;
        token_index u = member + 2;
        for (; u < end && angles > 0; u++) {
            if (is(u, preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
                is(u, preprocessing_op_or_punc::LEFT_BRACKET) ||
                is(u, preprocessing_op_or_punc::LEFT_BRACE))
                brackets++;
            else if (is(u, preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
                     is(u, preprocessing_op_or_punc::RIGHT_BRACKET) ||
                     is(u, preprocessing_op_or_punc::RIGHT_BRACE)) {
                if (!brackets)
                    break;
                brackets--;
            } else if (is(u, preprocessing_op_or_punc::SEMICOLON))
                break;
            else if (brackets)
                continue;
            else if (is(u, preprocessing_op_or_punc::LESS))
                angles++;
            else if (is(u, preprocessing_op_or_punc::GREATER))
                angles--;
            else if (is(u, preprocessing_op_or_punc::GREATER_GREATER))
                angles -= 2;
        }
        if (angles != 0 || u + 1 >= end ||
            !is(u, preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
            !is(u + 1, preprocessing_op_or_punc::RIGHT_PARENTHESIS))
            continue;
        (void)recovered_error_at(member,
                                 "the name of a member template of a "
                                 "dependent object expression or "
                                 "nested-name-specifier is prefixed by the "
                                 "keyword template",
                                 "temp.names");
    }
}

/*
 * Whether the translation unit spells the identifier name once: no
 * declaration anywhere can declare it ([basic.lookup]/1: a name is found
 * only by a declaration of it).
 */
bool semantic_analysis::spelled_once(uint32_t name)
{
    /* the counts extended to the tokens made since the last call: a
       scan per call made the check quadratic in the translation unit */
    for (; spelled_scanned < tokens.made(); spelled_scanned++) {
        token_index t{static_cast<uint32_t>(spelled_scanned)};
        if (tokens[t].kind != token_kind::identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        if (id >= spelled_counts.size()) {
            size_t old = spelled_counts.size();
            spelled_counts.resize(static_cast<size_t>(id) + 1 + old / 2);
            for (size_t k = old; k < spelled_counts.size(); k++)
                spelled_counts[k] = 0;
        }
        if (spelled_counts[id] < 2)
            spelled_counts[id]++;
    }
    if (name >= spelled_counts.size())
        return false;
    return spelled_counts[name] == 1;
}

/*
 * [temp.res]/10: "If a name does not depend on a
 * template-parameter ..., a declaration (or set of declarations) for that
 * name shall be in scope at the point where the name appears in the
 * template definition"; /2's example: T::A* a7 is a multiplication, "no
 * visible declaration of a7".  [impl.clang] clang reports "use of
 * undeclared identifier" there (with -fms-compatibility it looks into a
 * dependent base at the instantiation instead).  The rule takes the
 * operands of the binary and assignment operators ([expr.ass]/1) that are
 * an identifier no declaration
 * of the translation unit has (spelled_once), not a call's (argument-
 * dependent lookup, [temp.dep.candidate]), a member's or a qualified
 * name's, and none reserved to the implementation (_x: a builtin's).
 */
void semantic_analysis::undeclared_operands(SyntaxRef body)
{
    auto is = [&](token_index t, preprocessing_op_or_punc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    owned_array<SyntaxRef> work;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        bool binary = n.is(
            syntax_kind::multiplicative_expression,
            syntax_kind::additive_expression, syntax_kind::shift_expression,
            syntax_kind::relational_expression,
            syntax_kind::equality_expression, syntax_kind::and_expression,
            syntax_kind::exclusive_or_expression,
            syntax_kind::inclusive_or_expression,
            syntax_kind::logical_and_expression,
            syntax_kind::logical_or_expression,
            syntax_kind::assignment_expression);
        for (uint32_t i = n.size(); i > 0; i--) {
            SyntaxElement c = n[i - 1];
            if (!c.is_token()) {
                work.append(c);
                continue;
            }
            token_index t = c.token();
            if (!binary || tokens[t].kind != token_kind::identifier ||
                t <= body.first_token() || t + 1 >= body.end_token())
                continue;
            if (is(t - 1, preprocessing_op_or_punc::DOT) ||
                is(t - 1, preprocessing_op_or_punc::ARROW) ||
                is(t - 1, preprocessing_op_or_punc::COLON_COLON) ||
                is(t - 1, preprocessing_op_or_punc::TILDE) ||
                is(t + 1, preprocessing_op_or_punc::COLON_COLON) ||
                is(t + 1, preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
                is(t + 1, preprocessing_op_or_punc::LESS))
                continue;
            size_t length = 0;
            const char *spelling = tokens.pp.identifier_spelling(
                tokens.identifier(t) - 1, &length);
            if (!length || spelling[0] == '_' ||
                !spelled_once(tokens.identifier(t)))
                continue;
            (void)recovered_error_at(t,
                                     "a name that does not depend on a "
                                     "template-parameter is declared before "
                                     "the template definition",
                                     "temp.res");
        }
    }
}

/*
 * The class template's own name with its parameters as arguments
 * (A<T, U>, [temp.dep.type]/1.2), tokens first .. end: whether they are.
 */
bool semantic_analysis::names_current_instantiation(
    token_index first, token_index end, uint32_t name,
    const owned_array<uint32_t> &parameters)
{
    auto is = [&](token_index t, preprocessing_op_or_punc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    if (tokens[first].kind != token_kind::identifier ||
        tokens.identifier(first) != name)
        return false;
    if (end == first + 1)
        return true;
    if (parameters.empty() ||
        end != first + (2 * static_cast<uint32_t>(parameters.size()) + 2) ||
        !is(first + 1, preprocessing_op_or_punc::LESS) ||
        !is(end - 1, preprocessing_op_or_punc::GREATER))
        return false;
    for (uint32_t i = 0; i < parameters.size(); i++) {
        token_index p = first + 2 + 2 * i;
        if (tokens[p].kind != token_kind::identifier ||
            tokens.identifier(p) != parameters[i])
            return false;
        if (i + 1 < parameters.size() &&
            !is(p + 1, preprocessing_op_or_punc::COMMA))
            return false;
    }
    return true;
}

/*
 * The checks of a class template's definition (n its template-declaration,
 * specifier its class-specifier, name its name, outer its scope, its
 * parameters first .. + count of template_parameter_entities), over its
 * member-specification: the member functions' bodies by the rules of a
 * function template's, a member's type by the rules below.  A class with
 * a base has members the rules do not know of ([temp.local]/9: a
 * non-dependent base's members hide the template-parameters' names), so
 * the rules that need to know every name of the class leave it out.
 */
void semantic_analysis::class_template_definition_checks(
    SyntaxRef n, SyntaxRef specifier, uint32_t name, entity_index outer,
    uint32_t first, uint32_t count)
{
    if (instantiation_depth || substituting ||
        !specifier.is(syntax_kind::class_specifier) || !specifier.size() ||
        !n.is(syntax_kind::template_declaration) || !n.size())
        return;
    SyntaxRef head = specifier[0];
    SyntaxRef base_clause;
    for (SyntaxElement c : head.elements())
        if (c.is(syntax_kind::base_clause))
            base_clause = c;
    bool bases = static_cast<bool>(base_clause);
    owned_array<uint32_t> type_parameters, value_parameters, parameters;
    type_parameter_names(n[0], type_parameters);
    value_parameter_names(first, count, value_parameters);
    bool packs = false;
    for (uint32_t i = 0; i < count; i++) {
        packs = packs || template_parameter_is_pack(first + i);
        entity_index p = template_parameter_entities[first + i];
        if (p)
            parameters.append(entity_table[p].name);
    }
    if (parameters.size() != count)
        packs = true;
    bool ms = tokens.files.behavior.microsoft_compatibility;
    auto members = specifier.class_specifier().member_specification();
    if (!members)
        return;
    for (SyntaxElement m : members.elements()) {
        if (m.is(syntax_kind::function_definition)) {
            SyntaxRef f = m;
            SyntaxRef declarator, body;
            for (SyntaxElement c : f.elements())
                if (c.is(syntax_kind::function_body,
                         syntax_kind::function_try_block))
                    body = c;
                else if (!declarator && c.is(syntax_kind::ptr_declarator,
                                             syntax_kind::noptr_declarator,
                                             syntax_kind::declarator))
                    declarator = c;
            if (!body)
                continue;
            if (!bases && !value_parameters.empty())
                nontype_parameter_value_uses(body, value_parameters);
            if (!bases) {
                owned_array<uint32_t> objects;
                if (declarator)
                    dependent_function_parameters(declarator, body,
                                                  type_parameters, objects);
                if (!objects.empty() || !type_parameters.empty())
                    dependent_template_name_without_template(body, objects,
                                                             type_parameters);
            }
            if (!(ms && bases))
                undeclared_operands(body);
        }
        /* [temp.local]/5: the template's name from the enclosing scope
           (::X at namespace scope) is the class template, not the
           injected-class-name: a non-static data member's type needs
           its template arguments ([dcl.type.class.deduct]/2: no
           deduction there) */
        if (m.is(syntax_kind::member_declaration) && !outer) {
            SyntaxRef md = m;
            if (md.size() >= 2 && md[0].is(syntax_kind::decl_specifier_seq)) {
                bool other = false;
                SyntaxRef named;
                for (SyntaxElement s : SyntaxRef(md[0]).elements())
                    if (s.is(syntax_kind::simple_type_specifier))
                        named = s;
                    else if (!is_keyword(s, standard_keyword::const_) &&
                             !is_keyword(s, standard_keyword::volatile_) &&
                             !is_keyword(s, standard_keyword::mutable_))
                        other = true;
                /* the declarators: no function's (a member function
                   returning ::X is another error) */
                for (uint32_t i = 1; i < md.size(); i++)
                    if (!md[i].is_token()) {
                        SyntaxRef d = md[i];
                        for (token_index t = d.first_token(); t < d.end_token();
                             t++)
                            if (SyntaxElement::from_token(t).is(
                                    preprocessing_op_or_punc::LEFT_PARENTHESIS))
                                other = true;
                    }
                if (!other && named && named.size() == 2 &&
                    named[0].is(syntax_kind::nested_name_specifier) &&
                    SyntaxRef(named[0]).size() == 1 &&
                    SyntaxRef(named[0])[0].is(
                        preprocessing_op_or_punc::COLON_COLON) &&
                    named[1].is_token() &&
                    tokens[named[1].token()].kind == token_kind::identifier &&
                    tokens.identifier(named[1].token()) == name)
                    (void)recovered_error_at(
                        named[1].token(),
                        "the name of a class template from the enclosing "
                        "scope is the template, not the injected-class-name: "
                        "a template argument list is required",
                        "temp.local");
            }
        }
    }
    /* the typename-specifiers of the members (a nested class's are its
       own) */
    owned_array<SyntaxRef> work;
    work.append(members);
    while (!work.empty()) {
        SyntaxRef x = work.back();
        work.resize(work.size() - 1);
        if (x.is(syntax_kind::class_specifier))
            continue;
        if (x.is(syntax_kind::typename_specifier) && x.size() == 3 &&
            x[1].is(syntax_kind::nested_name_specifier) && x[2].is_token() &&
            tokens[x[2].token()].kind == token_kind::identifier) {
            SyntaxRef q = x[1];
            token_index member = x[2].token();
            uint32_t member_name = tokens.identifier(member);
            /* [temp.dep.type]/7: "If a qualified-id in which the
               nested-name-specifier refers to the current instantiation
               is not a member of the current instantiation or a member
               of an unknown specialization, the program is ill-formed
               even if the template containing the qualified-id is not
               instantiated"; with no base, a member of the current
               instantiation is one the class declares, so a name no
               declaration has (spelled_once) is none */
            if (!bases && !packs && q.size() >= 2 &&
                SyntaxRef(q)[q.size() - 1].is(
                    preprocessing_op_or_punc::COLON_COLON) &&
                names_current_instantiation(q.first_token(), q.end_token() - 1,
                                            name, parameters) &&
                spelled_once(member_name))
                (void)recovered_error_at(
                    member,
                    "a qualified name whose nested-name-specifier is the "
                    "current instantiation names a member of it",
                    "temp.dep.type");
            /* [temp.local]/4: "A lookup that finds an injected-class-name
               ... can result in an ambiguity in certain cases (for
               example, if it is found in more than one base class)": the
               class's name, then the name of the class template two
               non-dependent bases are different specializations of, as a
               type-name (no template-argument-list) */
            if (bases && q.size() == 2 && q[0].is_token() &&
                tokens[q[0].token()].kind == token_kind::identifier &&
                tokens.identifier(q[0].token()) == name &&
                ambiguous_injected_base(outer, base_clause, members,
                                        member_name, parameters))
                (void)recovered_error_at(
                    member,
                    "an injected-class-name found in more than one base "
                    "class is ambiguous",
                    "temp.local");
        }
        for (SyntaxElement c : x.elements())
            if (!c.is_token())
                work.append(c);
    }
}

/*
 * Whether name is the template-name of two base-specifiers of
 * base_clause that are simple-template-ids with different arguments
 * naming none of the parameters, of a class template, and no member of
 * members declares it.
 */
bool semantic_analysis::ambiguous_injected_base(
    entity_index outer, SyntaxRef base_clause, SyntaxRef members, uint32_t name,
    const owned_array<uint32_t> &parameters)
{
    auto is = [&](token_index t, preprocessing_op_or_punc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    owned_array<SyntaxRef> specializations;
    for (SyntaxElement c : base_clause.elements())
        if (c.is(syntax_kind::base_specifier_list))
            for (SyntaxElement b : SyntaxRef(c).elements())
                if (b.is(syntax_kind::simple_template_id))
                    specializations.append(b);
    owned_array<SyntaxRef> found;
    for (SyntaxRef s : specializations) {
        if (!s.size() || !s[0].is_token() ||
            tokens[s[0].token()].kind != token_kind::identifier ||
            tokens.identifier(s[0].token()) != name)
            continue;
        for (token_index t = s.first_token(); t < s.end_token(); t++)
            if (tokens[t].kind == token_kind::identifier)
                for (uint32_t p : parameters)
                    if (tokens.identifier(t) == p)
                        return false;
        found.append(s);
    }
    if (found.size() < 2)
        return false;
    /* (the same specialization twice is another error, [class.mi]/3) */
    bool different = false;
    SyntaxRef a = found[0];
    SyntaxRef b = found[1];
    if (a.end_token() - a.first_token() != b.end_token() - b.first_token())
        different = true;
    for (uint32_t i = 0; !different && a.first_token() + i < a.end_token();
         i++) {
        token_index x = a.first_token() + i;
        token_index y = b.first_token() + i;
        owned_buffer sx, sy;
        tokens.spelling(x, sx.get());
        tokens.spelling(y, sy.get());
        if (sx.size() != sy.size() ||
            memcmp(sx.data(), sy.data(), sx.size()) != 0)
            different = true;
    }
    if (!different)
        return false;
    /* the name a class template's ([temp.local]/1: its specializations'
       injected-class-names) */
    entity_index s = outer;
    while (s && !entity_table.find(s, name))
        s = entity_table[s].enclosing;
    if (!class_template_of(entity_table.find(s, name)))
        return false;
    /* no member of the class of the name: each use of it in the members
       follows :: */
    for (token_index t = members.first_token(); t < members.end_token(); t++)
        if (tokens[t].kind == token_kind::identifier &&
            tokens.identifier(t) == name &&
            (t == members.first_token() ||
             !is(t - 1, preprocessing_op_or_punc::COLON_COLON)))
            return false;
    return true;
}

/*
 * The names of a template-head's type parameters that are no packs
 * (class T, typename U), from its syntax.
 */
void semantic_analysis::type_parameter_names(SyntaxRef head,
                                             owned_array<uint32_t> &names) const
{
    if (!head || !head.is(syntax_kind::template_head))
        return;
    auto add = [&](SyntaxElement p) {
        if (!p.is(syntax_kind::type_parameter))
            return;
        SyntaxRef t = p;
        if (t.size() < 2 ||
            (!is_keyword(t[0], standard_keyword::class_) &&
             !is_keyword(t[0], standard_keyword::typename_)) ||
            !t[1].is_token() ||
            tokens[t[1].token()].kind != token_kind::identifier)
            return;
        names.append(tokens.identifier(t[1].token()));
    };
    for (SyntaxElement c : head.elements()) {
        if (c.is(syntax_kind::template_parameter_list))
            for (SyntaxElement p : SyntaxRef(c).elements())
                add(p);
        else
            add(c);
    }
}

/*
 * A function template defined at namespace scope whose definition the
 * parser kept in part as tokens (a statement it could not read): the rules
 * that read tokens, with its parameters' names from the syntax.  True when
 * one found an error (the declaration is then ill-formed, not unparsed).
 */
bool semantic_analysis::unparsed_template_checks(SyntaxRef n)
{
    if (!n.is(syntax_kind::template_declaration) || n.size() != 2 ||
        !n[1].is(syntax_kind::function_definition) || defining_class ||
        !is_namespace(current_scope) || instantiation_depth || substituting)
        return false;
    SyntaxRef f = n[1];
    if (f.size() != 3 || !f[0].is(syntax_kind::decl_specifier_seq) ||
        !f[2].is(syntax_kind::function_body))
        return false;
    SyntaxRef d = f[1];
    while (d && d.is(syntax_kind::ptr_declarator) && d.size())
        d = d[d.size() - 1];
    /* (an unqualified declarator-id: no member defined out of its class) */
    if (!d || !d.is(syntax_kind::noptr_declarator) || !d.size() ||
        !d[0].is_token() || tokens[d[0].token()].kind != token_kind::identifier)
        return false;
    owned_array<uint32_t> type_parameters;
    type_parameter_names(n[0], type_parameters);
    owned_array<uint32_t> objects;
    dependent_function_parameters(f[1], f[2], type_parameters, objects);
    bool before = analysing && analysing->recovered;
    if (!objects.empty() || !type_parameters.empty())
        dependent_template_name_without_template(f[2], objects,
                                                 type_parameters);
    return analysing && analysing->recovered && !before;
}

/*
 * The names of the non-type template-parameters first .. + count of
 * template_parameter_entities whose type is scalar and names no other
 * parameter (int i, X* p; not T t or auto a), packs left out.
 */
void semantic_analysis::value_parameter_names(
    uint32_t first_parameter, uint32_t count,
    owned_array<uint32_t> &value_parameters) const
{
    for (uint32_t i = 0; i < count; i++) {
        if (template_parameter_is_pack(first_parameter + i))
            continue;
        entity_index p = template_parameter_entities[first_parameter + i];
        if (!p || entity_table[p].kind != entity::Kind::none)
            continue;
        switch (type_table[entity_table[p].type.unqualified()].kind) {
        case type::Kind::fundamental:
        case type::Kind::pointer:
        case type::Kind::enumeration:
        case type::Kind::pointer_to_member:
            value_parameters.append(entity_table[p].name);
            break;
        default:
            break;
        }
    }
}

/*
 * The checks of one template's definition: a function template's at
 * namespace scope (n its template-declaration, its declarator and
 * function-body), its parameters first_parameter .. + count of
 * template_parameter_entities.  [temp.local]/6: "The name of a
 * template-parameter shall not be bound to any entity in its scope" (clang:
 * "declaration of 'i' shadows template parameter"), so outside a local
 * class every unqualified use of the name in the body names the parameter.
 */
void semantic_analysis::definition_checks(SyntaxRef n, SyntaxRef declarator,
                                          SyntaxRef body,
                                          uint32_t first_parameter,
                                          uint32_t count)
{
    if (instantiation_depth || substituting || !body)
        return;
    owned_array<uint32_t> value_parameters;
    owned_array<uint32_t> type_parameters;
    if (n.is(syntax_kind::template_declaration) && n.size())
        type_parameter_names(n[0], type_parameters);
    value_parameter_names(first_parameter, count, value_parameters);
    if (!value_parameters.empty())
        nontype_parameter_value_uses(body, value_parameters);
    owned_array<uint32_t> objects;
    dependent_function_parameters(declarator, body, type_parameters, objects);
    if (!objects.empty() || !type_parameters.empty())
        dependent_template_name_without_template(body, objects,
                                                 type_parameters);
    undeclared_operands(body);
}

} // namespace cplusplus
