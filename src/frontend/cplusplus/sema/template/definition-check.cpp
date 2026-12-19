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
void SemanticAnalysis::nontype_parameter_value_uses(
    SyntaxRef body, const OwnedArray<uint32_t> &names)
{
    auto names_parameter = [&](SyntaxElement x) {
        if (!x.is_token() || tokens[x.token()].kind != TokenKind::Identifier)
            return false;
        uint32_t name = tokens.identifier(x.token());
        for (uint32_t n : names)
            if (n == name)
                return true;
        return false;
    };
    auto modifies = [](SyntaxElement op) {
        return op.is(PreprocessingOpOrPunc::PlusPlus,
                     PreprocessingOpOrPunc::MinusMinus);
    };
    auto assigns = [](SyntaxElement op) {
        return op.is(
            PreprocessingOpOrPunc::Equal, PreprocessingOpOrPunc::PlusEqual,
            PreprocessingOpOrPunc::MinusEqual, PreprocessingOpOrPunc::StarEqual,
            PreprocessingOpOrPunc::SlashEqual,
            PreprocessingOpOrPunc::PercentEqual,
            PreprocessingOpOrPunc::CaretEqual,
            PreprocessingOpOrPunc::AmpersandEqual,
            PreprocessingOpOrPunc::BarEqual,
            PreprocessingOpOrPunc::LessLessEqual,
            PreprocessingOpOrPunc::GreaterGreaterEqual);
    };
    /* T& r = i: a decl-specifier-seq of keywords only (no typedef-name,
       which may name a const type), none of them const */
    auto non_const_keywords = [&](SyntaxRef specifiers) {
        if (!specifiers.is(SyntaxKind::DeclSpecifierSeq) || !specifiers.size())
            return false;
        for (SyntaxElement s : specifiers.elements())
            if (!s.is_token() || tokens[s.token()].kind != TokenKind::Keyword ||
                is_keyword(s, StandardKeyword::Const))
                return false;
        return true;
    };
    auto binds_reference = [&](SyntaxRef specifiers, SyntaxRef d) {
        if (!d.is(SyntaxKind::InitDeclarator) || d.size() != 2)
            return;
        DeclarationTail parts(d, 0);
        SyntaxRef declarator = parts.first;
        SyntaxRef init = parts.second;
        if (!declarator.is(SyntaxKind::PtrDeclarator) || declarator.size() != 2)
            return;
        SyntaxRef pointer = first_element(declarator.elements());
        if (!pointer.is(SyntaxKind::PtrOperator) || pointer.size() != 1 ||
            !first_element(pointer.elements())
                 .is(PreprocessingOpOrPunc::Ampersand) ||
            !init.is(SyntaxKind::BraceOrEqualInitializer) || init.size() != 2)
            return;
        DeclarationTail written(init, 0);
        if (!written.first.is(PreprocessingOpOrPunc::Equal) ||
            !names_parameter(written.second) || !non_const_keywords(specifiers))
            return;
        (void)recovered_error_at(
            written.second.token(),
            "a non-const lvalue reference cannot bind to a non-type "
            "template-parameter, a prvalue",
            "temp.param");
    };
    /* the nodes under body, without recursion (a tree is as deep as its
       source is nested); a local class's members may hide the name
       ([class.member.lookup]), so its body is left out */
    OwnedArray<SyntaxRef> work;
    work.append(body);
    OwnedArray<SyntaxElement> children;
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(SyntaxKind::ClassSpecifier))
            continue;
        DeclarationTail parts(n, 0);
        if (n.is(SyntaxKind::PostfixExpression) && n.size() == 2 &&
            names_parameter(parts.first) && modifies(parts.second))
            (void)recovered_error_at(parts.first.token(),
                                     "the operand of a postfix increment or "
                                     "decrement is a modifiable lvalue, not a "
                                     "non-type template-parameter",
                                     "temp.param");
        else if (n.is(SyntaxKind::UnaryExpression) && n.size() == 2 &&
                 names_parameter(parts.second) && modifies(parts.first))
            (void)recovered_error_at(parts.second.token(),
                                     "the operand of a prefix increment or "
                                     "decrement is a modifiable lvalue, not a "
                                     "non-type template-parameter",
                                     "temp.param");
        else if (n.is(SyntaxKind::UnaryExpression) && n.size() == 2 &&
                 names_parameter(parts.second) &&
                 parts.first.is(PreprocessingOpOrPunc::Ampersand))
            (void)recovered_error_at(parts.second.token(),
                                     "the operand of the unary & operator is "
                                     "an lvalue, not a non-type "
                                     "template-parameter of non-reference "
                                     "type",
                                     "temp.param");
        else if (n.is(SyntaxKind::AssignmentExpression) && n.size() == 3 &&
                 names_parameter(parts.first) && assigns(parts.second))
            (void)recovered_error_at(parts.first.token(),
                                     "the left operand of an assignment is a "
                                     "modifiable lvalue, not a non-type "
                                     "template-parameter",
                                     "temp.param");
        else if (n.is(SyntaxKind::SimpleDeclaration) && n.size() == 3) {
            SyntaxRef specifiers = parts.first;
            SyntaxRef list = parts.second;
            if (list.is(SyntaxKind::InitDeclaratorList))
                for (SyntaxElement d : list.elements())
                    binds_reference(specifiers, d);
            else
                binds_reference(specifiers, list);
        }
        /* (pushed last to first: the source's order popped) */
        children.resize(0);
        for (SyntaxElement child : n.elements())
            if (!child.is_token())
                children.append(child);
        while (!children.empty()) {
            work.append(children.back());
            children.resize(children.size() - 1);
        }
    }
}

/*
 * The function parameters of a definition whose type is a type
 * template-parameter of the template, cv-qualified, behind pointers or
 * references (T* p, const T& q): an expression naming one is type-dependent
 * ([temp.dep.expr]/3).  Only these simple forms; a parameter whose name a
 * declaration in the body may reuse (a nested block's) is left out.
 */
void SemanticAnalysis::dependent_function_parameters(
    SyntaxRef declarator, SyntaxRef body,
    const OwnedArray<uint32_t> &type_parameters,
    OwnedArray<uint32_t> &names) const
{
    auto is_type_parameter = [&](SyntaxElement x) {
        if (!x.is_token() || tokens[x.token()].kind != TokenKind::Identifier)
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
    while (d && d.is(SyntaxKind::PtrDeclarator, SyntaxKind::Declarator) &&
           d.size()) {
        if (d.is(SyntaxKind::PtrDeclarator))
            d = last_element(d.elements());
        else
            d = first_element(d.elements());
    }
    if (!d || !d.is(SyntaxKind::NoptrDeclarator) || d.size() != 2 ||
        !last_element(d.elements()).is(SyntaxKind::ParametersAndQualifiers))
        return;
    OwnedArray<SyntaxRef> parameters;
    for (SyntaxElement c : SyntaxRef(last_element(d.elements())).elements()) {
        if (c.is(SyntaxKind::ParameterDeclaration))
            parameters.append(c);
        else if (c.is(SyntaxKind::ParameterDeclarationList,
                      SyntaxKind::ParameterDeclarationClause))
            for (SyntaxElement p : SyntaxRef(c).elements())
                if (p.is(SyntaxKind::ParameterDeclaration))
                    parameters.append(p);
    }
    for (SyntaxRef p : parameters) {
        DeclarationTail parts(p, 0);
        if (parts.count != 2 || !parts.first.is(SyntaxKind::DeclSpecifierSeq))
            continue;
        /* the type: cv-qualifiers and one type template-parameter */
        uint32_t named = 0;
        bool simple = true;
        for (SyntaxElement x : SyntaxRef(parts.first).elements())
            if (is_type_parameter(x))
                named++;
            else if (!is_keyword(x, StandardKeyword::Const) &&
                     !is_keyword(x, StandardKeyword::Volatile))
                simple = false;
        if (!simple || named != 1)
            continue;
        /* the declarator: ptr-operators of *, & or && and cv-qualifiers,
           then the declarator-id */
        SyntaxElement id = parts.second;
        if (parts.second.is(SyntaxKind::PtrDeclarator)) {
            SyntaxRef pd = parts.second;
            id = last_element(pd.elements());
            uint32_t operators = pd.size() - 1;
            for (SyntaxElement part : pd.elements()) {
                if (!operators--)
                    break;
                if (!part.is(SyntaxKind::PtrOperator)) {
                    simple = false;
                    break;
                }
                for (SyntaxElement t : SyntaxRef(part).elements())
                    if (!t.is(PreprocessingOpOrPunc::Star,
                              PreprocessingOpOrPunc::Ampersand,
                              PreprocessingOpOrPunc::AmpersandAmpersand) &&
                        !is_keyword(t, StandardKeyword::Const) &&
                        !is_keyword(t, StandardKeyword::Volatile))
                        simple = false;
            }
        }
        if (!simple || !id.is_token() ||
            tokens[id.token()].kind != TokenKind::Identifier)
            continue;
        uint32_t name = tokens.identifier(id.token());
        if (!may_declare(body, name))
            names.append(name);
    }
}

/*
 * [basic.stc.dynamic.allocation]/1: "The first parameter shall have type
 * std::size_t", and [impl.clang] a first parameter that is a type
 * template-parameter ("'operator new' cannot take a dependent type as its
 * 1st parameter; use size_t") is the template's error, whatever its argument:
 * member m's operator new or new[] declared as operator new ( T [name] , ...
 */
void SemanticAnalysis::dependent_allocation_size(
    SyntaxRef m, const OwnedArray<uint32_t> &type_parameters)
{
    auto is_type_parameter = [&](TokenIndex t) {
        bool found = false;
        if (tokens[t].kind == TokenKind::Identifier)
            for (uint32_t n : type_parameters)
                found |= n == tokens.identifier(t);
        return found;
    };
    auto at_op = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    /* (the declaration alone: a function body's call of operator new is
       none) */
    TokenIndex end = m.end_token();
    for (TokenIndex t = m.first_token(); t < end; t++)
        if (at_op(t, PreprocessingOpOrPunc::LeftBrace)) {
            end = t;
            break;
        }
    for (TokenIndex t = m.first_token(); t + 3 < end; t++) {
        if (!is_keyword(SyntaxElement::from_token(t),
                        StandardKeyword::Operator) ||
            !is_keyword(SyntaxElement::from_token(t + 1), StandardKeyword::New))
            continue;
        TokenIndex j = t + 2;
        if (at_op(j, PreprocessingOpOrPunc::LeftBracket) &&
            at_op(j + 1, PreprocessingOpOrPunc::RightBracket))
            j += 2;
        if (!at_op(j, PreprocessingOpOrPunc::LeftParenthesis) || j + 2 >= end ||
            !is_type_parameter(j + 1))
            continue;
        /* the type alone, then its name or the end of the parameter */
        TokenIndex after = j + 2;
        if (tokens[after].kind == TokenKind::Identifier)
            after++;
        if (after < end &&
            (at_op(after, PreprocessingOpOrPunc::Comma) ||
             at_op(after, PreprocessingOpOrPunc::RightParenthesis))) {
            (void)recovered_error_at(
                j + 1,
                "the first parameter of an allocation function shall have "
                "type std::size_t, not a dependent type",
                "basic.stc.dynamic.allocation");
            dependent_allocation_errors.append(j + 1);
            return;
        }
    }
}

/*
 * Whether a declaration in body may declare name: an identifier of the
 * name where a declarator-id or another declaring name goes, or one in a
 * part the parser kept as tokens after a token a declaration's name may
 * follow (a type's name or keyword, *, &, a parenthesis).
 */
bool SemanticAnalysis::may_declare(SyntaxRef body, uint32_t name) const
{
    auto is_name = [&](TokenIndex t) {
        return tokens[t].kind == TokenKind::Identifier &&
               tokens.identifier(t) == name;
    };
    OwnedArray<SyntaxRef> work;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(SyntaxKind::Unparsed)) {
            for (TokenIndex t = n.first_token() + 1; t < n.end_token(); t++) {
                if (!is_name(t))
                    continue;
                TokenIndex before = t - 1;
                SyntaxElement b = SyntaxElement::from_token(before);
                if (b.is(PreprocessingOpOrPunc::Star,
                         PreprocessingOpOrPunc::Ampersand,
                         PreprocessingOpOrPunc::AmpersandAmpersand,
                         PreprocessingOpOrPunc::LeftParenthesis) ||
                    tokens[before].kind == TokenKind::Identifier ||
                    tokens[before].kind == TokenKind::Keyword)
                    return true;
            }
            continue;
        }
        bool declaring = n.is(
            SyntaxKind::SimpleDeclaration, SyntaxKind::InitDeclarator,
            SyntaxKind::InitDeclaratorList, SyntaxKind::PtrDeclarator,
            SyntaxKind::NoptrDeclarator, SyntaxKind::Declarator,
            SyntaxKind::IdentifierList, SyntaxKind::Condition,
            SyntaxKind::ForRangeDeclaration, SyntaxKind::ParameterDeclaration,
            SyntaxKind::ExceptionDeclaration, SyntaxKind::InitCapture,
            SyntaxKind::AliasDeclaration, SyntaxKind::NamespaceAliasDefinition,
            SyntaxKind::UsingDeclarator, SyntaxKind::TypeParameter,
            SyntaxKind::Enumerator);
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
void SemanticAnalysis::dependent_template_name_without_template(
    SyntaxRef body, const OwnedArray<uint32_t> &objects,
    const OwnedArray<uint32_t> &type_parameters)
{
    auto is = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    auto in = [](uint32_t name, const OwnedArray<uint32_t> &names) {
        for (uint32_t n : names)
            if (n == name)
                return true;
        return false;
    };
    TokenIndex first = body.first_token();
    TokenIndex end = body.end_token();
    /* the local classes' tokens, whose members may be other names */
    OwnedArray<SyntaxRef> work;
    OwnedArray<SyntaxRef> classes;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(SyntaxKind::ClassSpecifier)) {
            classes.append(n);
            continue;
        }
        for (SyntaxElement c : n.elements())
            if (!c.is_token())
                work.append(c);
    }
    auto in_class = [&](TokenIndex t) {
        for (SyntaxRef c : classes)
            if (t >= c.first_token() && t < c.end_token())
                return true;
        return false;
    };
    for (TokenIndex t = first + 1; t + 4 < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        TokenIndex access = t + 1;
        bool object =
            in(name, objects) && (is(access, PreprocessingOpOrPunc::Arrow) ||
                                  is(access, PreprocessingOpOrPunc::Dot));
        bool qualifier = in(name, type_parameters) &&
                         is(access, PreprocessingOpOrPunc::ColonColon);
        if (!object && !qualifier)
            continue;
        /* the name itself a primary expression or the first name of the
           nested-name-specifier (not typename T::x<1>, a type) */
        TokenIndex before = t - 1;
        if (is(before, PreprocessingOpOrPunc::Dot) ||
            is(before, PreprocessingOpOrPunc::Arrow) ||
            is(before, PreprocessingOpOrPunc::ColonColon) ||
            (tokens[before].kind == TokenKind::Keyword &&
             syntax_parser.keyword_of(tokens[before]) ==
                 StandardKeyword::Typename))
            continue;
        TokenIndex member = t + 2;
        if (tokens[member].kind != TokenKind::Identifier ||
            !is(member + 1, PreprocessingOpOrPunc::Less) || in_class(t))
            continue;
        /* the > that closes the <, outside parentheses and brackets */
        int angles = 1, brackets = 0;
        TokenIndex u = member + 2;
        for (; u < end && angles > 0; u++) {
            if (is(u, PreprocessingOpOrPunc::LeftParenthesis) ||
                is(u, PreprocessingOpOrPunc::LeftBracket) ||
                is(u, PreprocessingOpOrPunc::LeftBrace))
                brackets++;
            else if (is(u, PreprocessingOpOrPunc::RightParenthesis) ||
                     is(u, PreprocessingOpOrPunc::RightBracket) ||
                     is(u, PreprocessingOpOrPunc::RightBrace)) {
                if (!brackets)
                    break;
                brackets--;
            } else if (is(u, PreprocessingOpOrPunc::Semicolon))
                break;
            else if (brackets)
                continue;
            else if (is(u, PreprocessingOpOrPunc::Less))
                angles++;
            else if (is(u, PreprocessingOpOrPunc::Greater))
                angles--;
            else if (is(u, PreprocessingOpOrPunc::GreaterGreater))
                angles -= 2;
        }
        if (angles != 0 || u + 1 >= end ||
            !is(u, PreprocessingOpOrPunc::LeftParenthesis) ||
            !is(u + 1, PreprocessingOpOrPunc::RightParenthesis))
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
bool SemanticAnalysis::spelled_once(uint32_t name)
{
    /* the counts extended to the tokens made since the last call: a
       scan per call made the check quadratic in the translation unit */
    for (; spelled_scanned < tokens.made(); spelled_scanned++) {
        TokenIndex t{static_cast<uint32_t>(spelled_scanned)};
        if (tokens[t].kind != TokenKind::Identifier)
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
void SemanticAnalysis::undeclared_operands(SyntaxRef body)
{
    auto is = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    OwnedArray<SyntaxRef> work;
    work.append(body);
    OwnedArray<SyntaxElement> children;
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        bool binary = n.is(
            SyntaxKind::MultiplicativeExpression,
            SyntaxKind::AdditiveExpression, SyntaxKind::ShiftExpression,
            SyntaxKind::RelationalExpression, SyntaxKind::EqualityExpression,
            SyntaxKind::AndExpression, SyntaxKind::ExclusiveOrExpression,
            SyntaxKind::InclusiveOrExpression, SyntaxKind::LogicalAndExpression,
            SyntaxKind::LogicalOrExpression, SyntaxKind::AssignmentExpression);
        children.resize(0);
        for (SyntaxElement child : n.elements())
            children.append(child);
        while (!children.empty()) {
            SyntaxElement c = children.back();
            children.resize(children.size() - 1);
            if (!c.is_token()) {
                work.append(c);
                continue;
            }
            TokenIndex t = c.token();
            if (!binary || tokens[t].kind != TokenKind::Identifier ||
                t <= body.first_token() || t + 1 >= body.end_token())
                continue;
            if (is(t - 1, PreprocessingOpOrPunc::Dot) ||
                is(t - 1, PreprocessingOpOrPunc::Arrow) ||
                is(t - 1, PreprocessingOpOrPunc::ColonColon) ||
                is(t - 1, PreprocessingOpOrPunc::Tilde) ||
                is(t + 1, PreprocessingOpOrPunc::ColonColon) ||
                is(t + 1, PreprocessingOpOrPunc::LeftParenthesis) ||
                is(t + 1, PreprocessingOpOrPunc::Less))
                continue;
            size_t length = 0;
            const char *spelling = tokens.files.identifiers.spelling(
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
 * [class.base.init]/2: "In a mem-initializer-id an initial unqualified
 * identifier is looked up in the scope of the constructor's class"; it
 * shall name a non-static data member or a base.  Unqualified lookup
 * does not look in a dependent base ([temp.dep]/3), so an identifier no
 * declaration of the translation unit has (spelled_once) names neither
 * for every argument: [impl.clang] diagnosed at the definition.
 */
void SemanticAnalysis::undeclared_mem_initializer_ids(SyntaxRef body)
{
    OwnedArray<SyntaxRef> work;
    work.append(body);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        if (n.is(SyntaxKind::MemInitializer)) {
            SyntaxElement id = first_element(n.elements());
            if (id.is_token() &&
                tokens[id.token()].kind == TokenKind::Identifier &&
                spelled_once(tokens.identifier(id.token()))) {
                reported_definition_errors.append(id.token());
                (void)recovered_error_at(
                    id.token(),
                    "unless the mem-initializer-id names the constructor's "
                    "class, a non-static data member of the constructor's "
                    "class, or a direct or virtual base of that class, the "
                    "mem-initializer is ill-formed",
                    "class.base.init");
            }
            continue;
        }
        for (SyntaxElement child : n.elements())
            if (child.is_node())
                work.append(child);
    }
}

bool SemanticAnalysis::reported_at_definition(TokenIndex t) const
{
    bool reported = false;
    for (TokenIndex r : reported_definition_errors)
        reported = reported || r == t;
    return reported;
}

/*
 * [ext:clang_atomic] _Atomic after a member function's parameters is no
 * cv-qualifier of its type ([dcl.fct]/1): [impl.clang] the parser ends
 * the declarator before it ("expected ';' at end of declaration list"), in
 * the template's definition; the function is declared without it.
 */
void SemanticAnalysis::atomic_function_qualifiers(SyntaxRef members)
{
    OwnedArray<SyntaxRef> work;
    work.append(members);
    while (!work.empty()) {
        SyntaxRef n = work.back();
        work.resize(work.size() - 1);
        for (SyntaxElement child : n.elements()) {
            if (child.is_node()) {
                work.append(child);
                continue;
            }
            if (!n.is(SyntaxKind::ParametersAndQualifiers) ||
                syntax_parser.extension_keyword_of(tokens[child.token()]) !=
                    ExtensionKeyword::Atomic ||
                reported_at_definition(child.token()))
                continue;
            reported_definition_errors.append(child.token());
            (void)recovered_error_at(
                child.token(), "_Atomic is no cv-qualifier of a function type",
                "dcl.fct");
        }
    }
}

/*
 * The class template's own name with its parameters as arguments
 * (A<T, U>, [temp.dep.type]/1.2), tokens first .. end: whether they are.
 */
bool SemanticAnalysis::names_current_instantiation(
    TokenIndex first, TokenIndex end, uint32_t name,
    const OwnedArray<uint32_t> &parameters)
{
    auto is = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    if (tokens[first].kind != TokenKind::Identifier ||
        tokens.identifier(first) != name)
        return false;
    if (end == first + 1)
        return true;
    if (parameters.empty() || end != first + (2 * parameters.size() + 2) ||
        !is(first + 1, PreprocessingOpOrPunc::Less) ||
        !is(end - 1, PreprocessingOpOrPunc::Greater))
        return false;
    for (uint32_t i = 0; i < parameters.size(); i++) {
        TokenIndex p = first + 2 + 2 * i;
        if (tokens[p].kind != TokenKind::Identifier ||
            tokens.identifier(p) != parameters[i])
            return false;
        if (i + 1 < parameters.size() &&
            !is(p + 1, PreprocessingOpOrPunc::Comma))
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
/*
 * [enum.udecl]/1: "The elaborated-enum-specifier shall not name a dependent
 * type": an error of the template's definition, whatever its arguments
 * ([temp.res]/8; clang's "using-enum cannot name a dependent type"), so
 * diagnosed with the definition, and not again by an instantiation.  A name
 * that is a template parameter, in the nested-name-specifier or the
 * template-argument-list of the simple-template-id or alone, names a
 * dependent type ([temp.dep.type]/9); a name after :: is a member's, not
 * the parameter.
 */
void SemanticAnalysis::dependent_using_enum(
    SyntaxRef n, const OwnedArray<uint32_t> &parameters)
{
    OwnedArray<SyntaxRef> work;
    work.append(n);
    while (!work.empty()) {
        const SyntaxRef at = work.back();
        work.resize(work.size() - 1);
        if (!at.is(SyntaxKind::UsingEnumDeclaration)) {
            for (SyntaxElement c : at.elements())
                if (!c.is_token())
                    work.append(c);
            continue;
        }
        for (TokenIndex t = at.first_token() + 2; t < at.end_token(); t++) {
            if (tokens[t].kind != TokenKind::Identifier)
                continue;
            if (SyntaxElement::from_token(t - 1).is(
                    PreprocessingOpOrPunc::ColonColon))
                continue;
            for (uint32_t parameter : parameters) {
                if (parameter != tokens.identifier(t))
                    continue;
                (void)recovered_error_at(
                    t,
                    "the elaborated-enum-specifier of a using-enum-declaration "
                    "shall not name a dependent type",
                    "enum.udecl");
                reported_definition_errors.append(t);
                return;
            }
        }
    }
}

void SemanticAnalysis::class_template_definition_checks(
    SyntaxRef n, SyntaxRef specifier, uint32_t name, sema::Scope outer_scope,
    uint32_t first, uint32_t count)
{
    Optional<sema::Scope> outer = optional_scope(outer_scope);
    if (instantiation_depth || substituting ||
        !specifier.is(SyntaxKind::ClassSpecifier) || !specifier.size() ||
        !n.is(SyntaxKind::TemplateDeclaration) || !n.size())
        return;
    template_template_argument_counts(specifier, first, count);
    generic_lambdas_before_cxx14(specifier);
    SyntaxRef head = first_element(specifier.elements());
    SyntaxRef base_clause;
    for (SyntaxElement c : head.elements())
        if (c.is(SyntaxKind::BaseClause))
            base_clause = c;
    bool bases = static_cast<bool>(base_clause);
    OwnedArray<uint32_t> type_parameters, value_parameters, parameters;
    type_parameter_names(first_element(n.elements()), type_parameters);
    value_parameter_names(first, count, value_parameters);
    bool packs = false;
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(first, count))) {
        packs = packs || template_parameter_is_pack(first + i);
        Optional<sema::Declared> p = parameter;
        if (p)
            parameters.append(entity_table[p].name);
    }
    if (parameters.size() != count)
        packs = true;
    bool ms = tokens.files.behavior.microsoft_compatibility;
    auto members = specifier.class_specifier().member_specification();
    if (!members)
        return;
    atomic_function_qualifiers(members);
    dependent_using_enum(members, parameters);
    for (SyntaxElement m : members.elements()) {
        /* [impl.clang] a member whose syntax error the parser reported:
           the class template's error, as a class's (class_specifier) */
        if (m.is(SyntaxKind::Erroneous))
            record_recovered_error();
        if (m.is(SyntaxKind::MemberDeclaration, SyntaxKind::FunctionDefinition))
            dependent_allocation_size(m, type_parameters);
        if (m.is(SyntaxKind::FunctionDefinition)) {
            SyntaxRef f = m;
            SyntaxRef declarator, body;
            for (SyntaxElement c : f.elements())
                if (c.is(SyntaxKind::FunctionBody,
                         SyntaxKind::FunctionTryBlock))
                    body = c;
                else if (!declarator && c.is(SyntaxKind::PtrDeclarator,
                                             SyntaxKind::NoptrDeclarator,
                                             SyntaxKind::Declarator))
                    declarator = c;
            if (!body)
                continue;
            if (!bases && !value_parameters.empty())
                nontype_parameter_value_uses(body, value_parameters);
            if (!bases) {
                OwnedArray<uint32_t> objects;
                if (declarator)
                    dependent_function_parameters(declarator, body,
                                                  type_parameters, objects);
                if (!objects.empty() || !type_parameters.empty())
                    dependent_template_name_without_template(body, objects,
                                                             type_parameters);
            }
            if (!(ms && bases))
                undeclared_operands(body);
            undeclared_mem_initializer_ids(body);
        }
        /* [temp.local]/5: the template's name from the enclosing scope
           (::X at namespace scope) is the class template, not the
           injected-class-name: a non-static data member's type needs
           its template arguments ([dcl.type.class.deduct]/2: no
           deduction there) */
        if (m.is(SyntaxKind::MemberDeclaration) && !outer) {
            SyntaxRef md = m;
            if (md.size() >= 2 &&
                first_element(md.elements()).is(SyntaxKind::DeclSpecifierSeq)) {
                bool other = false;
                SyntaxRef named;
                for (SyntaxElement s :
                     SyntaxRef(first_element(md.elements())).elements())
                    if (s.is(SyntaxKind::SimpleTypeSpecifier))
                        named = s;
                    else if (!is_keyword(s, StandardKeyword::Const) &&
                             !is_keyword(s, StandardKeyword::Volatile) &&
                             !is_keyword(s, StandardKeyword::Mutable))
                        other = true;
                /* the declarators: no function's (a member function
                   returning ::X is another error) */
                for (SyntaxElement part : md.elements(1))
                    if (!part.is_token()) {
                        SyntaxRef d = part;
                        for (TokenIndex t = d.first_token(); t < d.end_token();
                             t++)
                            if (SyntaxElement::from_token(t).is(
                                    PreprocessingOpOrPunc::LeftParenthesis))
                                other = true;
                    }
                DeclarationTail qualified(named, 0);
                SyntaxElement scope = qualified.first, last = qualified.second;
                if (!other && named && named.size() == 2 &&
                    scope.is(SyntaxKind::NestedNameSpecifier) &&
                    scope.size() == 1 &&
                    first_element(scope.elements())
                        .is(PreprocessingOpOrPunc::ColonColon) &&
                    last.is_token() &&
                    tokens[last.token()].kind == TokenKind::Identifier &&
                    tokens.identifier(last.token()) == name)
                    (void)recovered_error_at(
                        last.token(),
                        "the name of a class template from the enclosing "
                        "scope is the template, not the injected-class-name: "
                        "a template argument list is required",
                        "temp.local");
            }
        }
    }
    /* the typename-specifiers of the members (a nested class's are its
       own) */
    OwnedArray<SyntaxRef> work;
    work.append(members);
    while (!work.empty()) {
        SyntaxRef x = work.back();
        work.resize(work.size() - 1);
        if (x.is(SyntaxKind::ClassSpecifier))
            continue;
        DeclarationTail typed(x, 1);
        if (x.is(SyntaxKind::TypenameSpecifier) && x.size() == 3 &&
            typed.first.is(SyntaxKind::NestedNameSpecifier) &&
            typed.second.is_token() &&
            tokens[typed.second.token()].kind == TokenKind::Identifier) {
            SyntaxRef q = typed.first;
            TokenIndex member = typed.second.token();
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
                last_element(q.elements())
                    .is(PreprocessingOpOrPunc::ColonColon) &&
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
            SyntaxElement qualifier = first_element(q.elements());
            if (bases && q.size() == 2 && qualifier.is_token() &&
                tokens[qualifier.token()].kind == TokenKind::Identifier &&
                tokens.identifier(qualifier.token()) == name &&
                ambiguous_injected_base(scope_at(index_of(outer)), base_clause,
                                        members, member_name, parameters))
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
bool SemanticAnalysis::ambiguous_injected_base(
    sema::Scope outer, SyntaxRef base_clause, SyntaxRef members, uint32_t name,
    const OwnedArray<uint32_t> &parameters)
{
    auto is = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    OwnedArray<SyntaxRef> specializations;
    for (SyntaxElement c : base_clause.elements())
        if (c.is(SyntaxKind::BaseSpecifierList))
            for (SyntaxElement b : SyntaxRef(c).elements())
                if (b.is(SyntaxKind::SimpleTemplateId))
                    specializations.append(b);
    OwnedArray<SyntaxRef> found;
    for (SyntaxRef s : specializations) {
        SyntaxElement written = first_element(s.elements());
        if (!s.size() || !written.is_token() ||
            tokens[written.token()].kind != TokenKind::Identifier ||
            tokens.identifier(written.token()) != name)
            continue;
        for (TokenIndex t = s.first_token(); t < s.end_token(); t++)
            if (tokens[t].kind == TokenKind::Identifier)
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
        TokenIndex x = a.first_token() + i;
        TokenIndex y = b.first_token() + i;
        OwnedBuffer sx, sy;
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
    sema::Scope s = outer;
    while (!s.is_global() && !s.bound(name))
        s = s.parent();
    if (!class_template_of(s.bound(name)))
        return false;
    /* no member of the class of the name: each use of it in the members
       follows :: */
    for (TokenIndex t = members.first_token(); t < members.end_token(); t++)
        if (tokens[t].kind == TokenKind::Identifier &&
            tokens.identifier(t) == name &&
            (t == members.first_token() ||
             !is(t - 1, PreprocessingOpOrPunc::ColonColon)))
            return false;
    return true;
}

/*
 * The names of a template-head's type parameters that are no packs
 * (class T, typename U), from its syntax.
 */
void SemanticAnalysis::type_parameter_names(SyntaxRef head,
                                            OwnedArray<uint32_t> &names) const
{
    if (!head || !head.is(SyntaxKind::TemplateHead))
        return;
    auto add = [&](SyntaxElement p) {
        if (!p.is(SyntaxKind::TypeParameter))
            return;
        SyntaxRef t = p;
        DeclarationTail parts(t, 0);
        if (t.size() < 2 ||
            (!is_keyword(parts.first, StandardKeyword::Class) &&
             !is_keyword(parts.first, StandardKeyword::Typename)) ||
            !parts.second.is_token() ||
            tokens[parts.second.token()].kind != TokenKind::Identifier)
            return;
        names.append(tokens.identifier(parts.second.token()));
    };
    for (SyntaxElement c : head.elements()) {
        if (c.is(SyntaxKind::TemplateParameterList))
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
bool SemanticAnalysis::unparsed_template_checks(SyntaxRef n)
{
    if (!n.is(SyntaxKind::TemplateDeclaration) || n.size() != 2 ||
        !last_element(n.elements()).is(SyntaxKind::FunctionDefinition) ||
        defining_class || !current_scope.namespace_scope() ||
        instantiation_depth || substituting)
        return false;
    SyntaxRef f = last_element(n.elements());
    DeclarationTail definition(f, 0);
    if (definition.count != 3 ||
        !definition.first.is(SyntaxKind::DeclSpecifierSeq) ||
        !definition.third.is(SyntaxKind::FunctionBody))
        return false;
    SyntaxRef d = definition.second;
    while (d && d.is(SyntaxKind::PtrDeclarator) && d.size())
        d = last_element(d.elements());
    /* (an unqualified declarator-id: no member defined out of its class) */
    if (!d || !d.is(SyntaxKind::NoptrDeclarator) || !d.size() ||
        !first_element(d.elements()).is_token() ||
        tokens[first_element(d.elements()).token()].kind !=
            TokenKind::Identifier)
        return false;
    OwnedArray<uint32_t> type_parameters;
    type_parameter_names(first_element(n.elements()), type_parameters);
    OwnedArray<uint32_t> objects;
    dependent_function_parameters(definition.second, definition.third,
                                  type_parameters, objects);
    bool before = analysing && analysing->recovered;
    if (!objects.empty() || !type_parameters.empty())
        dependent_template_name_without_template(definition.third, objects,
                                                 type_parameters);
    return analysing && analysing->recovered && !before;
}

/*
 * The names of the non-type template-parameters first .. + count of
 * template_parameter_entities whose type is scalar and names no other
 * parameter (int i, X* p; not T t or auto a), packs left out.
 */
void SemanticAnalysis::value_parameter_names(
    uint32_t first_parameter, uint32_t count,
    OwnedArray<uint32_t> &value_parameters) const
{
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(first_parameter, count))) {
        if (template_parameter_is_pack(first_parameter + i))
            continue;
        Optional<sema::Declared> p = parameter;
        if (!p || entity_table[p].kind != Entity::Kind::None)
            continue;
        switch (type_table[entity_table[p].type.unqualified()].kind) {
        case Type::Kind::Fundamental:
        case Type::Kind::Pointer:
        case Type::Kind::Enumeration:
        case Type::Kind::PointerToMember:
            value_parameters.append(entity_table[p].name);
            break;
        default:
            break;
        }
    }
}

/*
 * [temp.arg]/4 (with [temp.res]/6): a template template-parameter's
 * template-id in the template's definition has an argument for each of its
 * own parameters without a default, and no more than it has parameters
 * unless one is a pack: no specialization makes either valid ([impl.clang]
 * "too few/many template arguments for template template parameter").  A
 * pack expansion among the arguments counts for any number; a local class's
 * body may declare the name again and is left out.
 */
void SemanticAnalysis::template_template_argument_counts(SyntaxRef n,
                                                         uint32_t first,
                                                         uint32_t count)
{
    if (instantiation_depth || substituting || !n)
        return;
    OwnedArray<sema::Declared> templates;
    for (uint32_t i = 0; i < count; i++) {
        Optional<sema::Declared> p = template_parameter_entities[first + i];
        if (entity_table[p].kind == Entity::Kind::TemplateEntity &&
            entity_table[p].template_record && entity_table[p].name)
            templates.append(*p);
    }
    if (templates.empty())
        return;
    /* (n itself may be the class template's class-specifier) */
    OwnedArray<SyntaxRef> work;
    for (SyntaxElement c : n.elements())
        if (c.is_node())
            work.append(SyntaxRef(c));
    while (!work.empty()) {
        SyntaxRef x = work.back();
        work.resize(work.size() - 1);
        if (x.is(SyntaxKind::ClassSpecifier))
            continue;
        for (SyntaxElement c : x.elements())
            if (c.is_node())
                work.append(SyntaxRef(c));
        if (!x.is(SyntaxKind::SimpleTemplateId) || !x.size())
            continue;
        SyntaxElement name = first_element(x.elements());
        if (!name.is_identifier())
            continue;
        Optional<sema::Declared> named;
        for (sema::Declared p : templates)
            if (entity_table[p].name == tokens.identifier(name.token()))
                named = p;
        if (!named)
            continue;
        /* the arguments: the template-argument-list's elements, or the
           one argument */
        uint32_t given = 0;
        bool expansion = false;
        for (SyntaxElement c : x.elements(2)) {
            /* (a `>>` closing this list and an enclosing one is no argument) */
            if (c.is(PreprocessingOpOrPunc::Greater) ||
                c.is(PreprocessingOpOrPunc::GreaterGreater))
                break;
            if (c.is(SyntaxKind::TemplateArgumentList)) {
                for (SyntaxElement a : c.elements())
                    if (!a.is(PreprocessingOpOrPunc::Comma))
                        given++;
            } else {
                given++;
            }
        }
        for (TokenIndex t = x.first_token(); t < x.end_token(); t++)
            expansion = expansion ||
                        is_operator(tokens[t], PreprocessingOpOrPunc::Ellipsis);
        if (expansion)
            continue;
        const FunctionTemplate inner =
            function_templates[entity_table[named].template_record];
        uint32_t required = 0;
        bool pack = false;
        for (uint32_t k = 0; k < inner.parameter_count; k++) {
            TemplateParameterParts form;
            if (!template_parameter_form(
                    template_parameter_nodes[inner.first_parameter + k],
                    form)) {
                pack = true;
                break;
            }
            pack = pack || form.pack;
            if (!form.has_default && !form.pack)
                required = k + 1;
        }
        if (given < required)
            (void)recovered_error_at(name.token(),
                                     "too few template arguments for a "
                                     "template template-parameter",
                                     "temp.arg");
        else if (!pack && given > inner.parameter_count)
            (void)recovered_error_at(name.token(),
                                     "too many template arguments for a "
                                     "template template-parameter",
                                     "temp.arg");
    }
}

/*
 * [expr.prim.lambda]/5: generic lambdas are N3649's (C++14); before it
 * [impl.clang] clang's error "'auto' not allowed in lambda parameter",
 * which it reports at a template's definition: the lambdas under n with a
 * placeholder parameter type, before C++14.
 */
void SemanticAnalysis::generic_lambdas_before_cxx14(SyntaxRef n)
{
    if (instantiation_depth || substituting || !n ||
        tokens.files.behavior.edition >= StandardEdition::Cplusplus14)
        return;
    OwnedArray<SyntaxRef> work;
    for (SyntaxElement c : n.elements())
        if (c.is_node())
            work.append(SyntaxRef(c));
    while (!work.empty()) {
        SyntaxRef x = work.back();
        work.resize(work.size() - 1);
        for (SyntaxElement c : x.elements())
            if (c.is_node())
                work.append(SyntaxRef(c));
        if (!x.is(SyntaxKind::LambdaDeclarator))
            continue;
        OwnedArray<SyntaxRef> placeholders;
        if (abbreviated_clause(x, placeholders) && !placeholders.empty())
            (void)recovered_error_at(placeholders[0].first_token(),
                                     "a placeholder in a lambda's parameter "
                                     "type before C++14",
                                     "expr.prim.lambda");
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
void SemanticAnalysis::definition_checks(SyntaxRef n, SyntaxRef declarator,
                                         SyntaxRef body,
                                         uint32_t first_parameter,
                                         uint32_t count)
{
    if (instantiation_depth || substituting || !body)
        return;
    OwnedArray<uint32_t> value_parameters;
    OwnedArray<uint32_t> type_parameters;
    if (n.is(SyntaxKind::TemplateDeclaration) && n.size())
        type_parameter_names(first_element(n.elements()), type_parameters);
    value_parameter_names(first_parameter, count, value_parameters);
    if (!value_parameters.empty())
        nontype_parameter_value_uses(body, value_parameters);
    template_template_argument_counts(body, first_parameter, count);
    generic_lambdas_before_cxx14(body);
    OwnedArray<uint32_t> parameter_names;
    for (uint32_t type_parameter : type_parameters)
        parameter_names.append(type_parameter);
    for (uint32_t value_parameter : value_parameters)
        parameter_names.append(value_parameter);
    dependent_using_enum(body, parameter_names);
    OwnedArray<uint32_t> objects;
    dependent_function_parameters(declarator, body, type_parameters, objects);
    if (!objects.empty() || !type_parameters.empty())
        dependent_template_name_without_template(body, objects,
                                                 type_parameters);
    undeclared_operands(body);
}

} // namespace cplusplus
