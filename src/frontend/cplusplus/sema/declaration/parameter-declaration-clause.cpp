/*
 * parameter-declaration-clause.cpp: [dcl.fct] Functions: the parameters of a
 * function declarator.
 *
 *     parameters-and-qualifiers:
 *         ( parameter-declaration-clause ) cv-qualifier-seq_opt
 *             ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
 */
#include <array>
#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/*
 * Whether the tokens of a function declarator name an attribute whose
 * meaning counts the object (nonnull's indexes, lifetimebound,
 * lifetime_capture_by): not analysed for an explicit object member
 * function, for which clang diagnoses their use.  Kept out of the
 * declarator's function, which recurses with the instantiations.
 */
VNOINLINE bool SemanticAnalysis::counts_the_object(SyntaxRef parameters)
{
    for (TokenIndex t = parameters.first_token(); t < parameters.end_token();
         t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        OwnedBuffer spelling;
        tokens.spelling(t, spelling.get());
        auto is = [&](const char *name) {
            return spelling.size() == strlen(name) &&
                   !memcmp(spelling.data(), name, spelling.size());
        };
        if (is("nonnull") || is("lifetimebound") || is("lifetime_capture_by") ||
            is("lifetime_capture_by_this") || is("__nonnull__"))
            return true;
    }
    return false;
}

/* [impl.clang] whether clang::noescape is among the tokens from first */
bool SemanticAnalysis::names_noescape(TokenIndex first, TokenIndex end) const
{
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        size_t length = 0;
        const char *text = identifier_text(tokens.identifier(t), &length);
        const std::string_view name(text, length);
        if (name == "noescape" || name == "__noescape__")
            return true;
    }
    return false;
}

/*
 *     parameter-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq declarator = initializer-clause
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt = initializer-clause
 *
 * [dcl.fct]/5: "The type of each parameter (including function parameter
 * packs) is determined from its own decl-specifier-seq and declarator."
 */
AnalysisResult SemanticAnalysis::parameter_declaration(
    ParameterDeclaration n, QualifiedType &type, bool &unnamed, TokenIndex &id,
    SyntaxElement &default_argument)
{
    id = 0;
    default_argument = SyntaxElement();
    /* [dcl.fct]/3: the attribute-specifier-seq_opt before the
       decl-specifier-seq appertains to the parameter: those without effect
       (libc++'s [[__maybe_unused__]]), and GCC's whose rules set nothing
       (libc++'s __attribute__((noescape))), are left out */
    using Punct = PreprocessingOpOrPunc;
    uint32_t lead = 0;
    while (first_element(n.elements(lead)).is_node()) {
        auto c = first_element(n.elements(lead));
        if (c.gnu_attribute_specifier()) {
            GnuAttributeSet g;
            VTRY(r, gnu_attribute_specifier(c, g));
            /* (require_constant_initialization applies to global
               variables alone, clang's error elsewhere) */
            if (g.gnu_flags.has(GnuFlag::RequireConstantInitialization))
                return ill_formed(n,
                                  "require_constant_initialization only "
                                  "applies to variables with static or "
                                  "thread storage duration",
                                  "ext.gnu");
            /* (pass_object_size: the function's, as after the declarator) */
            if (g.gnu_flags.has(GnuFlag::PassObjectSize))
                pass_object_size_seen = true;
            if ((g.gnu_flags.without(GnuFlag::DefaultVisibility)
                     .without(GnuFlag::PassObjectSize)) ||
                g.aligned || g.section || g.abi_tag)
                break;
        } else if (!c.is(SyntaxKind::AttributeSpecifierSeq,
                         SyntaxKind::AttributeSpecifier) ||
                   !attributes_without_effect(c))
            break;
        if (names_noescape(c.first_token(), c.end_token()))
            noescape_parameters++;
        lead++;
    }
    const uint32_t noescape_before = noescape_parameters;
    /* [dcl.fct]/6 (C++23): this decl-specifier-seq declarator, an explicit
       object parameter: analysed as the parameter it declares; the clause
       makes the function one whose object is its first argument */
    if (first_element(n.elements(lead)).is(StandardKeyword::This))
        lead++;
    /* the children after the attributes left out */
    auto at = [&](uint32_t i) { return first_element(n.elements(lead + i)); };
    uint32_t child_count = n.size() - lead;
    /* [dcl.fct]/6 (C++23): this decl-specifier-seq declarator, an explicit
       object parameter: its meaning (the member function's object, its
       deduced type) is not analysed yet */
    /* [dcl.align]/1: an alignment-specifier is not applied to a function
       parameter */
    if (n.size() > lead &&
        first_element(n.elements(lead)).is(SyntaxKind::AlignmentSpecifier))
        return ill_formed(n,
                          "an alignment-specifier cannot be applied to a "
                          "function parameter",
                          "dcl.align");
    if (!at(0).decl_specifier_seq())
        return not_supported_because(
            n, "dcl.attr", "a parameter without a decl-specifier-seq");
    Specified s;
    /* [dcl.spec.auto]/3: auto before a declarator with a
       trailing-return-type (void g(auto (*f)() -> int)), no generic
       parameter type placeholder ([dcl.spec.auto]/2) */
    if (child_count > 1 && has_trailing_return_type(at(1)))
        placeholder_allowed = true;
    AnalysisResult r = with_value(parameter_specifiers, true, [&] {
        return decl_specifier_seq(at(0), s, true);
    });
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [dcl.type]/3: "at least one defining-type-specifier that is not a
       cv-qualifier shall appear in a complete type-specifier-seq or a
       complete decl-specifier-seq" */
    if (!s.has_type)
        return ill_formed(n,
                          "at least one defining-type-specifier that is not a "
                          "cv-qualifier shall appear in a complete "
                          "decl-specifier-seq",
                          "dcl.type");
    /* [ext:gnu_attributes] among a parameter's decl-specifiers: noreturn
       changes the type of the function it points to, the others have no
       rules for a parameter */
    if (s.gnu_flags.has(GnuFlag::PassObjectSize)) {
        pass_object_size_seen = true;
        s.gnu_flags = GnuFlags::from_raw(
            s.gnu_flags.raw() & ~GnuFlags(GnuFlag::PassObjectSize).raw());
    }
    if (s.gnu_flags || s.aligned || s.section)
        return not_supported_because(
            n, "ext.gnu", "a GNU attribute in a parameter's specifiers");
    type = s.type;
    unnamed = true;
    declared_pack = 0;
    /* [dcl.fct.default]/1: "If an initializer-clause is specified in a
       parameter-declaration this initializer-clause is used as a default
       argument" (default_arguments analyses it) */
    uint32_t declarator_count = child_count;
    for (uint32_t i = 1; i + 1 < child_count; i++)
        if (at(i).is(Punct::Equal)) {
            if (i + 2 != child_count)
                return not_supported_because(
                    n, "dcl.fct.default",
                    "a default argument not at the end of the parameter");
            default_argument = at(i + 1);
            declarator_count = i;
        }
    if (declarator_count == 1)
        return misplaced_function_qualifiers(n, type, false);
    if (declarator_count > 2)
        return not_supported_because(
            n, "dcl.fct", "a parameter-declaration with extra parts");
    DeclaratorMeaning m;
    pack_declarator = true;
    {
        /* [ext:clang_vla] a parameter's array bound may read an earlier
           parameter (int v[n]): the array adjusts to a pointer */
        ScopedValue<bool> run_time(variable_length_declarator, true);
        /* (a constructor's own template-id lets no parameter have one) */
        ScopedValue<bool> no_template_id(declarator_template_id, false);
        r = declarator(n, at(1), type, m);
    }
    pack_declarator = false;
    if (r == AnalysisResult::WellFormed) {
        VTRY_SET(r, misplaced_function_qualifiers(n, type, false));
    }
    if (r == AnalysisResult::WellFormed &&
        noescape_parameters != noescape_before &&
        names_noescape(first_token(at(0)), n.end_token()))
        return not_supported_because(
            n, "dcl.fct",
            "a parameter's function type with a noescape parameter");
    declared_pack = m.pack;
    unnamed = !m.has_id;
    if (m.has_id)
        id = m.id;
    /* [ext:gnu_attributes] an attribute on a parameter: noreturn changes
       the type of the function it points to, the others have no rules for
       a parameter */
    if (m.gnu_flags.has(GnuFlag::PassObjectSize)) {
        pass_object_size_seen = true;
        m.gnu_flags = GnuFlags::from_raw(
            m.gnu_flags.raw() & ~GnuFlags(GnuFlag::PassObjectSize).raw());
    }
    if (r == AnalysisResult::WellFormed &&
        (m.gnu_flags || m.aligned || m.section || m.asm_label))
        return not_supported_because(
            n, "ext.gnu", "a GNU attribute or asm label on a parameter");
    return r;
}

/*
 * [dcl.fct]/6: "A function type with a cv-qualifier-seq or a ref-qualifier
 * (including a type named by typedef-name) shall appear only as: the
 * function type for a non-static member function, the function type to
 * which a pointer to member refers, the top-level function type of a
 * function typedef declaration or alias-declaration, the type-id of a
 * template-argument for a type-parameter, or the type-id of the default
 * argument of a type-parameter."  Whether type, the type of what n
 * declares (or an operand of a pointer, a reference, a parameter or a
 * return type), is such a type where it may not appear; a member declared
 * by a typedef-name of one is a member function whose cv-qualifier-seq
 * analysis keeps as the entity's, not analysed.
 */
AnalysisResult
SemanticAnalysis::misplaced_function_qualifiers(SyntaxRef n, QualifiedType type,
                                                bool member)
{
    const struct Type &f = type_table[type.unqualified()];
    if (f.kind != Type::Kind::Function ||
        (!f.function_cv && f.function_ref == RefQualifier::None))
        return AnalysisResult::WellFormed;
    if (member)
        return not_supported_because(
            n, "dcl.fct", "a member's parameter of a qualified function type");
    /* (a member function template's specialization's is a member's:
       [temp.mem]; libstdc++'s default_delete<T[]>::operator() const) */
    if (instantiating &&
        !is_namespace(declared_or_none(
            entity_table[instantiations[InstantiationRef::from_number(
                                            instantiating)]
                             .template_entity]
                .enclosing)))
        return AnalysisResult::WellFormed;
    return ill_formed(n,
                      "a function type with a cv-qualifier-seq or a "
                      "ref-qualifier shall appear only as the function type "
                      "for a non-static member function, the function type "
                      "to which a pointer to member refers, the top-level "
                      "function type of a typedef declaration or "
                      "alias-declaration, or a template-argument",
                      "dcl.fct");
}

/*
 * [dcl.fct]/1: "In a declaration T D where D has the form
 *     D1 ( parameter-declaration-clause ) cv-qualifier-seq_opt
 *         ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
 * ... the type of the declarator-id in D is derived-declarator-type-list
 * noexcept_opt function of parameter-type-list cv-qualifier-seq_opt
 * ref-qualifier_opt returning T".
 */
bool SemanticAnalysis::defines_function(SyntaxRef parameters) const
{
    /* the clause of a pointer or reference to function, `(*f(int))(A)`, is
       not the one a body after it defines */
    TokenIndex open = parameters.first_token();
    while (open.index() &&
           (tokens[open].kind != TokenKind::OperatorOrPunctuator ||
            preprocessing_op_or_punc_primary(tokens[open].op_or_punc) !=
                PreprocessingOpOrPunc::LeftParenthesis))
        open--;
    if (open.index()) {
        int nested = 0;
        bool declarator = false;
        for (TokenIndex t = open;;) {
            t--;
            const Token &k = tokens[t];
            if (k.kind != TokenKind::OperatorOrPunctuator) {
                if (!nested)
                    break;
                continue;
            }
            PreprocessingOpOrPunc p =
                preprocessing_op_or_punc_primary(k.op_or_punc);
            if (p == PreprocessingOpOrPunc::RightParenthesis) {
                if (nested)
                    declarator = true;
                nested++;
            } else if (p == PreprocessingOpOrPunc::LeftParenthesis) {
                nested--;
                if (!nested)
                    break;
            } else if (!nested) {
                break;
            } else if (p == PreprocessingOpOrPunc::Star ||
                       p == PreprocessingOpOrPunc::Ampersand) {
                declarator = true;
            }
            if (!t.index())
                break;
        }
        if (declarator)
            return false;
    }
    int depth = 0;
    for (TokenIndex t = parameters.end_token();; t++) {
        const Token &k = tokens[t];
        if (k.kind == TokenKind::EndOfFile)
            return false;
        if (k.kind == TokenKind::Keyword) {
            if (depth == 0 &&
                syntax_parser.keyword_of(k) == StandardKeyword::Try)
                return true;
            continue;
        }
        if (k.kind != TokenKind::OperatorOrPunctuator)
            continue;
        switch (preprocessing_op_or_punc_primary(k.op_or_punc)) {
        case PreprocessingOpOrPunc::LeftParenthesis:
        case PreprocessingOpOrPunc::LeftBracket:
            depth++;
            break;
        case PreprocessingOpOrPunc::RightParenthesis:
        case PreprocessingOpOrPunc::RightBracket:
            if (depth == 0)
                return false;
            depth--;
            break;
        case PreprocessingOpOrPunc::LeftBrace:
        case PreprocessingOpOrPunc::Colon:
            if (depth == 0)
                return true;
            break;
        case PreprocessingOpOrPunc::Semicolon:
        case PreprocessingOpOrPunc::Comma:
        case PreprocessingOpOrPunc::Equal:
            if (depth == 0)
                return false;
            break;
        default:
            break;
        }
    }
}

AnalysisResult SemanticAnalysis::function(SyntaxRef parameters,
                                          QualifiedType &type)
{
    /* [dcl.fct]/11: "Functions shall not have a return type of type array or
       function" */
    Type::Kind returned = type_table[type.unqualified()].kind;
    if (returned == Type::Kind::Array || returned == Type::Kind::Function) {
        /* a qualified function type is the more specific rule's */
        VTRY(r, misplaced_function_qualifiers(parameters, type, false));
        return ill_formed(parameters,
                          "functions shall not have a return type of type "
                          "array or function",
                          "dcl.fct");
    }
    /* the outermost declarator's alone: a parameter's own function type
       keeps its specification */
    const bool guide = forming_guide_type;
    forming_guide_type = false;
    using Punct = PreprocessingOpOrPunc;
    /* the parameter-declarations and the ellipsis, from the clause and its
       list: ( clause ) is the first and last child */
    OwnedArray<SyntaxRef> declarations2;
    bool variadic = false, closed = false;
    TokenIndex clause_ellipsis = 0;
    OwnedArray<SyntaxElement> work;
    Qualifiers cv = cv_none, type_cv = cv_none;
    RefQualifier ref = RefQualifier::None, type_ref = RefQualifier::None;
    bool may_qualify = in_member_declarator;
    /* [except.spec]/1: the noexcept-specifier */
    bool specified_exceptions = false, non_throwing = false;
    SyntaxRef exceptions = 0, dynamic_exceptions = 0;
    OwnedArray<SyntaxElement> clause_part;
    listed_elements(parameters, clause_part);
    for (uint32_t i = clause_part.size(); i-- > 0;) {
        auto c = clause_part[i];
        if (c.is(Punct::RightParenthesis)) {
            closed = true;
        } else if (!closed) {
            /* a lambda-declarator's decl-specifier-seq (mutable, constexpr,
               consteval) and trailing-return-type: lambda_expression's */
            if (parameters.lambda_declarator() &&
                (c.decl_specifier_seq() || c.trailing_return_type() ||
                 (c.is_token() &&
                  tokens[c.token()].kind == TokenKind::Keyword)))
                continue;
            /* [ext:gnu_attributes] after the parameters: the
               declarator's (declarator takes them) */
            if (c.is_node() && only_gnu_attributes(tree, c))
                continue;
            /* [dcl.fct]/1: the cv-qualifier-seq of a member function's
               declarator ([class.mfct.non-static]/5); [dcl.fct]/6 of
               another function type: part of the type, valid where the
               type is a pointer to member's or a typedef-name's
               (checked where the function type is used) */
            Qualifiers *qualified = &cv;
            if (!may_qualify)
                qualified = &type_cv;
            if (auto seq = c.cv_qualifier_seq()) {
                bool all = true;
                Qualifiers added;
                for (auto q : seq.elements()) {
                    StandardKeyword k = StandardKeyword::None;
                    if (q.is_token())
                        k = q.keyword();
                    if (k == StandardKeyword::Const)
                        added |= cv_const;
                    else if (k == StandardKeyword::Volatile)
                        added |= cv_volatile;
                    /* [ext:gnu_restrict] __restrict: the member function's
                       this is a restrict pointer (part of its type) */
                    else if (q.is_token() && syntax_parser.extension_keyword_of(
                                                 tokens[q.token()]) ==
                                                 ExtensionKeyword::Restrict)
                        added |= cv_restrict;
                    /* [ext:microsoft_unaligned] */
                    else if (q.is_token() && syntax_parser.extension_keyword_of(
                                                 tokens[q.token()]) ==
                                                 ExtensionKeyword::Unaligned)
                        added |= cv_unaligned;
                    else
                        all = false;
                }
                if (all && !qualified->any(added)) {
                    *qualified |= added;
                    continue;
                }
                return not_supported_because(
                    parameters, "dcl.fct",
                    "a misplaced cv-qualifier-seq in a function declarator");
            }
            StandardKeyword kw = StandardKeyword::None;
            if (c.is_token())
                kw = c.keyword();
            if (kw == StandardKeyword::Const && !qualified->has(cv_const)) {
                *qualified |= cv_const;
                continue;
            }
            if (kw == StandardKeyword::Volatile &&
                !qualified->has(cv_volatile)) {
                *qualified |= cv_volatile;
                continue;
            }
            if (c.is_token() &&
                syntax_parser.extension_keyword_of(tokens[c.token()]) ==
                    ExtensionKeyword::Restrict &&
                !qualified->has(cv_restrict)) {
                *qualified |= cv_restrict;
                continue;
            }
            if (c.is_token() &&
                syntax_parser.extension_keyword_of(tokens[c.token()]) ==
                    ExtensionKeyword::Unaligned &&
                !qualified->has(cv_unaligned)) {
                *qualified |= cv_unaligned;
                continue;
            }
            /* [ext:clang_atomic] _Atomic is no cv-qualifier of a
               function's cv-qualifier-seq ([dcl.fct]/1): clang ends the
               declarator before it ("expected ';'"), the function
               declared without it (in a class template, reported at its
               definition: atomic_function_qualifiers) */
            if (c.is_token() &&
                syntax_parser.extension_keyword_of(tokens[c.token()]) ==
                    ExtensionKeyword::Atomic) {
                if (!reported_at_definition(c.token())) {
                    reported_definition_errors.append(c.token());
                    VTRY(r, recovered_error_at(
                                c.token(),
                                "_Atomic is no cv-qualifier of a function type",
                                "dcl.fct"));
                }
                continue;
            }
            /* [dcl.fct]/1 ref-qualifier: a member function's own is kept
               beside its cv-qualifier-seq (function_ref) */
            if (c.is(Punct::Ampersand) || c.is(Punct::AmpersandAmpersand)) {
                RefQualifier written = RefQualifier::Rvalue;
                if (c.is(Punct::Ampersand))
                    written = RefQualifier::Lvalue;
                if (may_qualify) {
                    if (ref != RefQualifier::None)
                        return not_supported_because(parameters, "dcl.fct",
                                                     "a second ref-qualifier");
                    ref = written;
                    continue;
                }
                if (type_ref == RefQualifier::None) {
                    type_ref = written;
                    continue;
                }
            }
            if (c.noexcept_specifier() && !specified_exceptions) {
                /* analysed once the parameters are known */
                specified_exceptions = true;
                exceptions = c;
                continue;
            }
            /* [except.spec]/1 (C++14): a dynamic-exception-specification;
               analysed once the parameters are known */
            if (c.dynamic_exception_specification() && !specified_exceptions) {
                specified_exceptions = true;
                dynamic_exceptions = c;
                continue;
            }
            /* a generic lambda's requires-clause (lambda_constraint) */
            if (c.requires_clause())
                continue;
            /* [dcl.attr.grammar]/5: attributes after the parameters
               appertain to the function type; one without effect changes
               nothing */
            if (c.is(SyntaxKind::AttributeSpecifierSeq,
                     SyntaxKind::AttributeSpecifier) &&
                attributes_without_effect(c))
                continue;
            /* a ref-qualifier, attributes, a cv-qualifier-seq of a type
               that is not a member function's */
            {
                auto r = not_supported(parameters, "dcl.fct");
                std::array<char, 96> text;
                const char *what = "a token";
                if (c.is_node())
                    what = syntax_kind_name(c.kind());
                snprintf(text.data(), sizeof text, "after the parameters: %s",
                         what);
                last_unsupported_detail(text.data(), strlen(text.data()));
                return r;
            }
        }
    }
    /* a function declarator of the parameters is not the member's */
    in_member_declarator = false;
    if (clause_part[0].is(Punct::LeftParenthesis))
        for (uint32_t i = 1; !clause_part[i].is(Punct::RightParenthesis); i++)
            work.append(clause_part[i]);
    for (size_t k = 0; k < work.size(); k++) {
        auto c = work[k];
        if (c.is(Punct::Comma))
            continue;
        if (c.is(Punct::Ellipsis)) {
            variadic = true;
            clause_ellipsis = c.token();
            continue;
        }
        if (c.is(SyntaxKind::ParameterDeclarationClause,
                 SyntaxKind::ParameterDeclarationList)) {
            for (auto item : c.elements())
                work.append(item);
            continue;
        }
        if (!c.parameter_declaration())
            return not_supported_because(
                parameters, "dcl.fct",
                "an unexpected item in a parameter list");
        declarations2.append(c);
    }
    OwnedArray<QualifiedType> list;
    OwnedArray<ParameterMeaning> named;
    uint32_t empty_pack = 0;
    /* [dcl.fct]/6 (C++23): only the first parameter of a member function's
       declarator may be `this T x` */
    bool explicit_object = false;
    for (size_t k = 0; k < declarations2.size(); k++) {
        /* [dcl.fct]/3 (C++23): parameter-declaration: attribute-specifier-seq
           opt this opt decl-specifier-seq ...: the keyword leads the
           declaration (a `this` of a default argument is the
           initializer's, [dcl.fct.default]/8) */
        bool has_this = false;
        for (auto child : declarations2[k].elements()) {
            if (child.is(SyntaxKind::AttributeSpecifierSeq))
                continue;
            has_this = child.is(StandardKeyword::This);
            break;
        }
        if (!has_this)
            continue;
        /* (before C++23 clang declares the function all the same) */
        if (!k && may_qualify &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus23) {
            VTRY(before, recovered_error_at(declarations2[k].first_token(),
                                            "an explicit object parameter "
                                            "before C++23",
                                            "dcl.fct"));
        }
        if (k || !may_qualify)
            return ill_formed(declarations2[k],
                              "an explicit object parameter that "
                              "is not the first of a member "
                              "function's",
                              "dcl.fct");
        explicit_object = true;
    }
    if (explicit_object && counts_the_object(parameters))
        return not_supported_because(
            parameters, "dcl.fct",
            "an attribute that counts the object, on a function with an "
            "explicit object parameter");
    for (size_t k = 0; k < declarations2.size(); k++) {
        QualifiedType t;
        bool unnamed = true;
        TokenIndex id = 0;
        SyntaxElement default_argument;
        /* [temp.variadic]/5: a function parameter pack of an
           instantiation, whose type names a pack: one parameter per
           element */
        uint32_t elements = 0;
        TokenIndex ellipsis = 0;
        VTRY(r, parameter_pack_expansion(declarations2[k],
                                         k + 1 == declarations2.size() &&
                                             !variadic,
                                         elements, ellipsis));
        /* [dcl.fct]/22: the clause's own "..." after the last parameter,
           whose type names a pack, is that pack's expansion (an
           instantiation's: R (*)(A...) with A bound to its elements) */
        bool clause_expansion = false;
        if (!ellipsis && variadic && k + 1 == declarations2.size()) {
            bool has_pack =
                expansion_count(declarations2[k].first_token(),
                                declarations2[k].end_token(), elements);
            if (!has_pack) {
                for (auto seq : declarations2[k].elements()) {
                    if (!seq.decl_specifier_seq())
                        continue;
                    Optional<sema::Pack> pack =
                        find_pack(invented_parameter_name(seq));
                    if (pack) {
                        elements = entity_table[pack].member_count;
                        has_pack = true;
                    }
                    break;
                }
            }
            if (has_pack) {
                clause_expansion = true;
                ellipsis = clause_ellipsis;
            }
        }
        if (ellipsis && k == 0 && explicit_object)
            return ill_formed(declarations2[k],
                              "an explicit object parameter shall not be a "
                              "function parameter pack",
                              "dcl.fct");
        if (ellipsis) {
            /* [temp.variadic]/5: a pattern that names a pack of the
               template's own only inside an expansion of its own
               (tuple_element<I, tuple<Args...>>...) expands the bound pack
               alone: its elements depend on that template's parameters,
               each one parameter */
            TokenIndex pattern_end = declarations2[k].end_token();
            if (!clause_expansion && ellipsis < pattern_end)
                pattern_end = ellipsis;
            bool names_own_pack = false;
            uint32_t bound_elements = 0;
            expansion_count(declarations2[k].first_token(), pattern_end,
                            bound_elements, names_own_pack);
            uint32_t pack_name = 0;
            if (!clause_expansion &&
                tokens[ellipsis + 1].kind == TokenKind::Identifier)
                pack_name = tokens.identifier(ellipsis + 1);
            for (uint32_t e = 0; e < elements; e++) {
                {
                    ExpansionScope scope(*this, true, e);
                    r = parameter_declaration(declarations2[k], t, unnamed, id,
                                              default_argument);
                }
                if (r != AnalysisResult::WellFormed)
                    return r;
                if ((!clause_expansion && declared_pack != ellipsis) ||
                    default_argument ||
                    (depends_on_template_parameter(t) && names_own_pack))
                    return not_supported_because(
                        declarations2[k], "temp.variadic",
                        "a parameter pack form that is not expanded");
                const struct Type &element = type_table[t.unqualified()];
                if ((element.kind == Type::Kind::Fundamental &&
                     element.fundamental == FundamentalType::Void))
                    return not_supported_because(
                        declarations2[k], "temp.variadic",
                        "a parameter pack expanding to void");
                if (element.kind == Type::Kind::Array)
                    t = QualifiedType::make(
                        type_table.pointer_to(element.operand), cv_none);
                else if (element.kind == Type::Kind::Function)
                    t = QualifiedType::make(type_table.pointer_to(t), cv_none);
                list.append(QualifiedType::make(t.unqualified(), cv_none));
                ParameterMeaning parameter;
                parameter.type = t;
                parameter.declaration = declarations2[k];
                parameter.pack_name = pack_name;
                named.append(parameter);
            }
            /* an empty pack's name: the pack of no parameters */
            if (!elements)
                empty_pack = pack_name;
            if (clause_expansion)
                variadic = false;
            continue;
        }
        /* [basic.scope.param]/1: a parameter's name is in scope from its
           point of declaration ([basic.scope.pdecl]/1), so a later
           parameter's declaration (an array bound, a decltype) finds it */
        sema::Scope outer = current_scope;
        if (names_earlier_parameter(declarations2[k], named))
            open_parameter_scope(named, 0);
        bool named_before = argument_named;
        argument_named = false;
        r = parameter_declaration(declarations2[k], t, unnamed, id,
                                  default_argument);
        bool parameter_dependent = argument_named;
        argument_named = named_before || parameter_dependent;
        current_scope = outer;
        if (r != AnalysisResult::WellFormed)
            return r;
        if (k == 0 && explicit_object) {
            /* [dcl.fct]/6 (C++23): the explicit object parameter */
            if (declared_pack)
                return ill_formed(declarations2[k],
                                  "an explicit object parameter shall not "
                                  "be a function parameter pack",
                                  "dcl.fct");
            if (default_argument)
                return ill_formed(declarations2[k],
                                  "an explicit object parameter shall not "
                                  "have a default argument",
                                  "dcl.fct.default");
            const struct Type &object = type_table[t.unqualified()];
            if (object.kind == Type::Kind::Fundamental &&
                object.fundamental == FundamentalType::Void)
                return ill_formed(declarations2[k],
                                  "an explicit object parameter shall not "
                                  "have type void",
                                  "dcl.fct");
        }
        if (declared_pack) {
            /* [temp.variadic]/5: a template's own function parameter
               pack, of a type that names a template parameter pack
               (function_template_definition checks which), the last
               parameter; [dcl.fct]/22's T... of a type that names none is
               the clause's ellipsis, not analysed */
            /* ([dcl.fct]/? a pack need not be last: it is then a
               non-deduced context, which calls and ordering do not yet
               analyse) */
            if (default_argument)
                return ill_formed(declarations2[k],
                                  "a parameter pack cannot have a default "
                                  "argument",
                                  "temp.param");
            /* [temp.variadic]/5: the type of a named function parameter
               pack shall contain a template parameter pack */
            /* (a pack named in an exception specification is one the type
               contains, which depends_on_template_parameter does not see) */
            bool exception_specified = false;
            for (TokenIndex k2 = declarations2[k].first_token();
                 k2 != declarations2[k].end_token(); k2++) {
                const StandardKeyword kw = syntax_parser.keyword_of(tokens[k2]);
                if (kw == StandardKeyword::Noexcept ||
                    kw == StandardKeyword::Throw)
                    exception_specified = true;
            }
            if (!depends_on_template_parameter(t) && !unnamed &&
                !exception_specified)
                return ill_formed(declarations2[k],
                                  "the type of a function parameter pack "
                                  "contains no unexpanded parameter pack",
                                  "temp.variadic");
            if (!depends_on_template_parameter(t))
                return not_supported_because(
                    declarations2[k], "temp.variadic",
                    "a parameter pack of a type naming no template parameter");
            t = QualifiedType::make(
                type_table.pack_expansion_of(
                    QualifiedType::make(t.unqualified(), cv_none)),
                cv_none);
        }
        const struct Type &record = type_table[t.unqualified()];
        bool is_void = record.kind == Type::Kind::Fundamental &&
                       record.fundamental == FundamentalType::Void;
        if (is_void) {
            /* [dcl.fct]/4: "A parameter list consisting of a single unnamed
               parameter of non-dependent type void is equivalent to an
               empty parameter list.  Except for this special case, a
               parameter shall not have type cv void." */
            if (declarations2.size() == 1 && unnamed && !t.cv() && !variadic &&
                !substituted_void(declarations2[k]))
                break;
            return ill_formed(declarations2[k],
                              "except for a parameter list consisting of a "
                              "single unnamed parameter of non-dependent type "
                              "void, a parameter shall not have type cv void",
                              "dcl.fct");
        }
        /* [dcl.fct]/5: "After determining the type of each parameter, any
           parameter of type array of T or of function type T is adjusted to
           be pointer to T.  After producing the list of parameter types,
           any top-level cv-qualifiers modifying a parameter type are
           deleted when forming the function type." */
        /* [class.abstract]/3 (Note), [dcl.fct.def.general]/2: a
           parameter of abstract class type is checked where the function
           is defined or called ([expr.call]/7, call_with); a declaration
           alone has it (P0929R2, which clang applies to every edition) */
        if (abstract_class(t)) {
            /* [impl.clang] C++17's [temp.deduct]/8.12, which clang keeps
               after P0929R2: a substitution that makes a parameter of
               abstract class type fails */
            if (substituting)
                return AnalysisResult::IllFormed;
            /* [dcl.fct.def.general]/2: "The type of a parameter or the
               return type for a function definition shall not be a (possibly
               cv-qualified) class type that is ... abstract within the
               function body" */
            /* [impl.clang] the function is declared all the same: a later
               declaration of the name is judged on its own */
            if (defines_function(parameters)) {
                AnalysisResult checked =
                    access_error(declarations2[k],
                                 "the type of a parameter of a function "
                                 "definition shall not be an abstract "
                                 "class",
                                 "dcl.fct.def.general");
                if (checked != AnalysisResult::WellFormed)
                    return checked;
            }
        }
        if (record.kind == Type::Kind::Array)
            t = QualifiedType::make(type_table.pointer_to(record.operand),
                                    cv_none);
        else if (record.kind == Type::Kind::Function)
            t = QualifiedType::make(type_table.pointer_to(t), cv_none);
        if (has_variable_bound(t))
            return not_supported_because(
                declarations2[k], "dcl.array",
                "a parameter of variably modified type");
        list.append(QualifiedType::make(t.unqualified(), cv_none));
        ParameterMeaning parameter;
        parameter.id = id;
        parameter.type = t;
        parameter.declaration = declarations2[k];
        parameter.default_argument = default_argument;
        parameter.argument_dependent = parameter_dependent;
        named.append(parameter);
    }
    /* [dcl.fct]/22: a trailing "..." after a parameter whose type is a
       template parameter pack (R (*)(A...)) is that pack's expansion, not
       C's ellipsis */
    if (variadic && !list.empty() &&
        names_template_parameter_pack(list.back())) {
        list.back() = QualifiedType::make(
            type_table.pack_expansion_of(list.back()), cv_none);
        variadic = false;
    }
    /* the last function declarator to finish is a function definition's
       own: the ones in its parameters finish before it */
    function_parameters.clear();
    for (const ParameterMeaning &parameter : named)
        function_parameters.append(parameter);
    function_empty_pack = empty_pack;
    function_cv = cv;
    function_ref = ref;
    function_explicit_object = explicit_object;
    /* [except.spec]/1: none written, the function's implicit one
       (resolved_exceptions) */
    ExceptionSpecification value;
    value.written = specified_exceptions;
    /* [temp.inst]/15: the exception specification of a specialization's
       member function is instantiated when it is needed, not with the class:
       its types are not analysed with the member's declaration (C++98
       made it with the class) */
    SyntaxRef deferred_dynamic;
    if (dynamic_exceptions &&
        !(may_qualify &&
          tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
          defining_class &&
          entity_table[scope_of(defining_class)].instantiation)) {
        /* [diff.cpp14.except]/1: removed from C++17; clang's error,
           -Wno-dynamic-exception-spec turns it off, and keeps the
           function; an error of the template's definition, whatever the
           arguments, not of a specialization's */
        if (analysing && !tokens.files.behavior.has(
                             LanguageFeature::DynamicExceptionSpecifications)) {
            VTRY(r, recoverable_extension_used(
                        DiagnosticId::SemaDynamicExceptionSpecification,
                        dynamic_exceptions.first_token()));
        }
        OwnedArray<uint32_t> types;
        size_t unsupported_before = unsupported.size();
        SubstitutionMark listed_mark = mark_substitution();
        AnalysisResult listed =
            dynamic_exception_types(dynamic_exceptions, may_qualify, types);
        /* [temp.inst]/15: a member of a class template specialization has
           its exception specification instantiated only when needed (B<int>
           with throw(typename U::type), cwg1330): one that fails for these
           arguments is not an error of the class's instantiation
           ([impl.clang] from C++11 on; before it the class's instantiation
           fails, cwg1330's FIXME) */
        bool lazy =
            listed != AnalysisResult::WellFormed && may_qualify &&
            /* (before C++11 a name not found yet only: a member class
               declared later, cwg1330's B<int>, which clang accepts
               [impl.clang]) */
            ((listed == AnalysisResult::Unsupported &&
              unsupported.size() > unsupported_before &&
              !strcmp(unsupported[unsupported_before].subclause,
                      "basic.lookup.unqual")) ||
             tokens.files.behavior.has(LanguageFeature::RvalueReferences)) &&
            defining_class &&
            entity_table[scope_of(defining_class)].instantiation;
        if (lazy) {
            undo_substitution(listed_mark);
            unsupported.resize(unsupported_before);
            value.allows = ExceptionSpecification::Allowance::Unknown;
            /* [impl.clang] before C++11 a member class declared later is
               "not yet instantiated" here, an error of the class's
               instantiation; once the translation unit has had an error,
               clang says nothing more (FindInstantiatedDecl) and keeps the
               function with a specification that allows every exception:
               a pointer with a dynamic specification is "not superset of
               source" whatever it lists (cwg1330's bpf1, bpf2, bpf4) */
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
                if (!diagnostics.error_count && !substituting)
                    return ill_formed(dynamic_exceptions,
                                      "a member class named before its "
                                      "declaration in a class template's "
                                      "exception specification is not yet "
                                      "instantiated",
                                      "temp.inst");
                value.allows = ExceptionSpecification::Allowance::All;
            }
        } else if (listed == AnalysisResult::Unsupported && may_qualify &&
                   defining_class &&
                   !entity_table[scope_of(defining_class)].instantiation) {
            /* [class.mem]/6: a member's exception specification is a
               complete-class context: a type declared later in the class
               is not found here yet; the specification is analysed at the
               class's closing } (member_noexcept_specifiers), unknown
               until then */
            unsupported.resize(unsupported_before);
            value.allows = ExceptionSpecification::Allowance::Unknown;
            deferred_dynamic = dynamic_exceptions;
        } else {
            /* a name no scope has, in the exception specification of a
               function that is no member declarator's (a pointer to
               function: not a complete-class context): clang's "unknown
               type name" */
            if (listed == AnalysisResult::Unsupported &&
                unsupported.size() == unsupported_before + 1) {
                const UnsupportedConstruct &u = unsupported[unsupported_before];
                if (!strcmp(u.subclause, "basic.lookup.unqual") && !u.holder &&
                    !u.follows_error && !u.follows_ill_formed_member &&
                    strstr(u.detail, "no scope has it")) {
                    unsupported.resize(unsupported_before);
                    return ill_formed(dynamic_exceptions,
                                      "unknown type name in an exception "
                                      "specification",
                                      "basic.lookup.unqual");
                }
            }
            VTRY(r, listed);
            value = dynamic_exception_value(dynamic_exceptions, types);
        }
    } else if (dynamic_exceptions) {
        /* not analysed with the declaration ([temp.inst]/15): but throw()
           lists nothing to analyse (an override of libstdc++'s
           codecvt::do_encoding() const throw() compares with it) */
        if (dynamic_exceptions.end_token() - dynamic_exceptions.first_token() ==
            3) {
            OwnedArray<uint32_t> none;
            value = dynamic_exception_value(dynamic_exceptions, none);
            value.written = specified_exceptions;
        } else {
            value.allows = ExceptionSpecification::Allowance::Unknown;
        }
    }
    deferred_noexcept = deferred_dynamic;
    deferred_first_parameter = deferred_parameter_count = 0;
    /* [temp.inst]/15's specification, which is not instantiated yet: one
       that needs itself without end is not accepted for that */
    if (exceptions && may_qualify && defining_class &&
        entity_table[scope_of(defining_class)].instantiation && !guide &&
        noexcept_needs_itself(exceptions.first_token() - 1,
                              exceptions.end_token(),
                              entity_table[scope_of(defining_class)].name))
        return not_supported_because(
            exceptions, "temp.inst",
            "an exception specification that needs itself through its own "
            "template");
    bool value_dependent = false;
    if (exceptions && !guide) {
        /* [temp.inst]/15: a specialization's noexcept-specifier is
           instantiated only when needed, so in a substitution one that is
           ill-formed for the arguments leaves the specification unknown and
           the candidate viable (llvm's cl::apply(O, Ms...) finding
           std::apply by ADL, whose noexcept names tuple_size_v<M>) */
        bool tentative = substituting && substituting_function_declarator;
        /* (a member of a specialization being instantiated: one nothing
           needs is never analysed, libstdc++'s unique_ptr<void>::operator*
           with noexcept(noexcept(*declval<void *>())) */
        if (may_qualify && defining_class &&
            entity_table[scope_of(defining_class)].instantiation)
            tentative = true;
        SubstitutionMark noexcept_mark = mark_substitution();
        size_t unsupported_before = unsupported.size();
        /* (the expression may name a function type, whose declarator
           takes function_parameters for its own: libc++'s equal_to<void>
           over optionals, through a nested instantiation) */
        AnalysisResult specified{};
        {
            FunctionParameterGuard guard(*this, false);
            Optional<LambdaContext &> outer = declaring_lambda;
            /* [impl.clang] not after parentheses, where clang reads it before
               it knows whether the lambda is mutable */
            if (parameters.lambda_declarator() &&
                !clause_part[0].is(Punct::LeftParenthesis))
                declaring_lambda = declarator_lambda;
            specified = parameter_scope_noexcept(exceptions, may_qualify,
                                                 non_throwing, value_dependent);
            declaring_lambda = outer;
        }
        bool failed = false;
        if (specified != AnalysisResult::WellFormed) {
            if (!tentative)
                return specified;
            undo_substitution(noexcept_mark);
            unsupported.resize(unsupported_before);
            failed = true;
        }
        if (failed || value_dependent || deferred_noexcept)
            value.allows = ExceptionSpecification::Allowance::Unknown;
        else if (non_throwing)
            value.allows = ExceptionSpecification::Allowance::None;
        else
            value.allows = ExceptionSpecification::Allowance::All;
    }
    function_exceptions = value;
    if (abstract_class(type)) {
        /* [impl.clang] in a substitution, a return type of abstract class
           type is a deduction failure, as C++17's [temp.deduct]/11.11 had
           it (libc++'s T __declval(long) beside T&& __declval(int) for an
           abstract T: the other one is chosen) */
        if (substituting)
            return ill_formed(parameters,
                              "attempting to create a function type whose "
                              "return type is an abstract class type is a "
                              "deduction failure",
                              "temp.deduct");
        /* a return type of abstract class type: as a parameter's */
        /* ([impl.clang] a member function so declared is kept: the class
           may lack it here) */
        if (defines_function(parameters) && defining_class)
            classes_kept_ill_formed.append(defining_class.value());
        if (defines_function(parameters)) {
            AnalysisResult checked =
                access_error(parameters,
                             "the return type of a function "
                             "definition shall not be an abstract "
                             "class",
                             "dcl.fct.def.general");
            if (checked != AnalysisResult::WellFormed)
                return checked;
        }
        /* (a declaration alone has it, P0929R2) */
    }
    /* [except.spec]/2: part of the type since C++17 (P0012R1); before it
       a function's own, which nothing analysed asks about */
    bool dependent_noexcept = false;
    Optional<sema::DependentEntity> noexcept_param;
    if (!tokens.files.behavior.has(
            LanguageFeature::ExceptionSpecificationInType)) {
        non_throwing = false;
    } else if (value_dependent && exceptions) {
        dependent_noexcept = true;
        TokenIndex first = exceptions.first_token() + 2;
        TokenIndex end = exceptions.end_token() - 1;
        while (first + 1 < end &&
               tokens[first].kind == TokenKind::OperatorOrPunctuator &&
               preprocessing_op_or_punc_primary(tokens[first].op_or_punc) ==
                   PreprocessingOpOrPunc::LeftParenthesis &&
               tokens[end - 1].kind == TokenKind::OperatorOrPunctuator &&
               preprocessing_op_or_punc_primary(tokens[end - 1].op_or_punc) ==
                   PreprocessingOpOrPunc::RightParenthesis) {
            first++;
            end--;
        }
        if (first + 1 == end && tokens[first].kind == TokenKind::Identifier)
            noexcept_param =
                value_parameter_named(SyntaxElement::from_token(first));
    }
    type = QualifiedType::make(
        type_table.function(type, {list.data(), list.size()}, variadic,
                            non_throwing, type_cv, type_ref, dependent_noexcept,
                            index_of(noexcept_param)),
        cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [except.spec]/1 (C++14): "type-id-list: type-id ..._opt ...", and
 * /3 of C++14: "A type cv T, 'array of T', or 'function returning T' in an
 * exception-specification is adjusted to T, pointer to T, or pointer to
 * function returning T, respectively.  A type denoted in an
 * exception-specification shall not denote an incomplete type, a pointer or
 * reference to an incomplete type other than cv void*, or an rvalue
 * reference type."  A member function's specification is a complete-class
 * context ([class.mem]/6): a class being defined is not incomplete there.
 * The exception specification is not part of the type before C++17 and a
 * dynamic one is potentially throwing after it.
 */
AnalysisResult
SemanticAnalysis::dynamic_exception_types(SyntaxRef n, bool member,
                                          OwnedArray<uint32_t> &types)
{
    /* [temp.variadic]/5: type-id ... is one type-id for each element of
       the packs it names; in the template's own declaration they are not
       known (the types are dependent) */
    SyntaxElement pending;
    for (auto c : n.elements()) {
        if (pending && c.is(PreprocessingOpOrPunc::Ellipsis)) {
            uint32_t count = 0;
            bool own = false;
            bool known = expansion_count(pending.first_token(),
                                         pending.end_token(), count, own);
            /* (a pattern with an expansion within it, or packs of
               different lengths) */
            if (!known && !own)
                return not_supported_because(
                    pending, "temp.variadic",
                    "a dynamic exception specification's pack expansion "
                    "whose packs are not known");
            for (uint32_t k = 0; known && k < count; k++) {
                ExpansionScope element(*this, true, k, true);
                placeholder_forbidden = "in an exception specification";
                VTRY_VALUE(type, type_id(pending));
                VTRY(r, dynamic_exception_type(pending, member, type, types));
            }
            pending = SyntaxElement();
            continue;
        }
        if (pending) {
            placeholder_forbidden = "in an exception specification";
            VTRY_VALUE(type, type_id(pending));
            VTRY(r, dynamic_exception_type(pending, member, type, types));
            pending = SyntaxElement();
        }
        if (c.is(SyntaxKind::TypeIdList)) {
            VTRY(r, dynamic_exception_types(c, member, types));
            continue;
        }
        if (c.is(SyntaxKind::TypeId))
            pending = c;
    }
    if (pending) {
        placeholder_forbidden = "in an exception specification";
        VTRY_VALUE(type, type_id(pending));
        VTRY(r, dynamic_exception_type(pending, member, type, types));
    }
    return AnalysisResult::WellFormed;
}

/* [except.spec]/2 (C++14): one type of a dynamic-exception-specification,
   appended to types */
AnalysisResult
SemanticAnalysis::dynamic_exception_type(SyntaxElement c, bool member,
                                         QualifiedType type,
                                         OwnedArray<uint32_t> &types)
{
    types.append(type.unqualified().index());
    QualifiedType base = type;
    const struct Type *t = &type_table[base.unqualified()];
    bool through = false;
    if (t->kind == Type::Kind::Pointer ||
        t->kind == Type::Kind::LvalueReference) {
        through = true;
        base = t->operand;
        t = &type_table[base.unqualified()];
    }
    if (t->kind == Type::Kind::Fundamental &&
        (t->fundamental != FundamentalType::Void || through))
        return AnalysisResult::WellFormed;
    /* (a reference to a pointer, or a pointer to one: a complete type
       whatever it points to) */
    if (through && t->kind == Type::Kind::Pointer)
        return AnalysisResult::WellFormed;
    if (t->kind == Type::Kind::Enumeration ||
        t->kind == Type::Kind::PointerToMember ||
        t->kind == Type::Kind::TemplateParameter ||
        t->kind == Type::Kind::Dependent)
        return AnalysisResult::WellFormed;
    if (t->kind == Type::Kind::ClassType &&
        entity_table[t->entity].kind == Entity::Kind::ClassType &&
        (member || size_of_type(base)))
        return AnalysisResult::WellFormed;
    return not_supported_because(
        c, "except.spec",
        "a dynamic exception specification type of this kind");
}

/* [dcl.fct]/22: "An abbreviated function template is equivalent to a
   function template whose template-parameter-list includes one invented
   type template-parameter for each generic parameter type placeholder of
   the function declaration, in order of appearance": auto or
   type-constraint auto among a parameter's decl-specifiers */
bool SemanticAnalysis::generic_placeholder(SyntaxRef seq) const
{
    for (auto c : seq.elements()) {
        if (c.placeholder_type_specifier())
            c = c.back();
        if (c.is(StandardKeyword::Auto))
            return true;
    }
    return false;
}

/* whether a declarator's ... precedes its declarator-id, outside the
   parameters of a function declarator in it */
static bool declares_pack(SyntaxElement n)
{
    /* (a parameter-declaration's declarator, or one nested in it; not a
       parameters-and-qualifiers or an array bound's expression) */
    for (auto c : n.elements()) {
        if (c.is(PreprocessingOpOrPunc::Ellipsis))
            return true;
        if (c.is(SyntaxKind::PtrDeclarator, SyntaxKind::NoptrDeclarator,
                 SyntaxKind::PtrAbstractDeclarator,
                 SyntaxKind::NoptrAbstractDeclarator) &&
            declares_pack(c))
            return true;
    }
    return false;
}

/* whether a parameter-declaration's declarator has a trailing-return-type
   ([dcl.spec.auto]/2: its auto is then no generic parameter type
   placeholder) */
static bool trailing_return_declarator(SyntaxElement parameter)
{
    for (auto c : parameter.elements()) {
        if (c.is_token() || c.decl_specifier_seq())
            continue;
        if (c.is(SyntaxKind::TrailingReturnType))
            return true;
        if (trailing_return_declarator(c))
            return true;
    }
    return false;
}

/* the parameter-declarations of a parameter-declaration-clause (or its
   list) and the "..." tokens, in order */
static void flatten_parameters(SyntaxElement n,
                               OwnedArray<SyntaxElement> &items)
{
    for (auto c : n.elements()) {
        if (c.is(SyntaxKind::ParameterDeclarationClause,
                 SyntaxKind::ParameterDeclarationList))
            flatten_parameters(c, items);
        else
            items.append(c);
    }
}

bool SemanticAnalysis::abbreviated_parameters(
    SyntaxRef declaration, OwnedArray<SyntaxRef> &parameters) const
{
    auto d = declaration;
    if (d.template_declaration()) {
        if (d.size() != 2 || !first_element(d.elements(1)).is_node())
            return true;
        d = first_element(d.elements(1));
    }
    if (!d.is(SyntaxKind::FunctionDefinition, SyntaxKind::SimpleDeclaration,
              SyntaxKind::MemberDeclaration))
        return true;
    /* the parameters-and-qualifiers of the function the declarator
       declares (not those of a function type in its return type) */
    SyntaxElement list;
    for (auto c : d.elements())
        if (c.is(SyntaxKind::InitDeclarator, SyntaxKind::Declarator,
                 SyntaxKind::GnuDeclarator, SyntaxKind::PtrDeclarator,
                 SyntaxKind::NoptrDeclarator)) {
            list = DeclaratorParts(c).parameters();
            break;
        }
    if (!list)
        return true;
    return abbreviated_clause(list, parameters);
}

/* the generic parameter type placeholders among the parameter-declarations
   of list (a parameters-and-qualifiers or a lambda-declarator), in order:
   abbreviated_parameters' */
bool SemanticAnalysis::abbreviated_clause(
    SyntaxElement list, OwnedArray<SyntaxRef> &parameters) const
{
    OwnedArray<SyntaxElement> items;
    flatten_parameters(list, items);
    for (size_t i = 0; i < items.size(); i++) {
        auto c = items[i];
        if (!c.parameter_declaration())
            continue;
        for (auto seq : c.elements()) {
            if (!seq.decl_specifier_seq())
                continue;
            if (!generic_placeholder(seq) || trailing_return_declarator(c))
                break;
            /* [dcl.fct]/22: "The invented type template-parameter is a
               template parameter pack if the corresponding parameter-
               declaration declares a function parameter pack": its
               declarator's ... (not one of a nested function
               declarator's parameters), or the clause's own after the
               parameter (auto&&...: [dcl.fct]/21's ambiguity resolves to
               a pack, as the placeholder's type depends on its
               invented parameter) */
            bool pack = declares_pack(c);
            if (i + 1 < items.size() &&
                items[i + 1].is(PreprocessingOpOrPunc::Ellipsis) && !pack) {
                /* the clause's ...: after a declarator-id C's variadic
                   ellipsis ([dcl.fct]/21: auto x...), after no
                   declarator or one of ptr-operators a pack (clang:
                   auto&&...); another abstract declarator ((*)(int)...)
                   is not decided here */
                bool named = false, plain = true;
                for (auto d : c.elements()) {
                    if (d.decl_specifier_seq())
                        continue;
                    if (d.is_token()) {
                        /* (a declarator that is just its declarator-id) */
                        if (!d.is(PreprocessingOpOrPunc::Equal))
                            named = true;
                        continue;
                    }
                    if (!d.is(SyntaxKind::PtrAbstractDeclarator))
                        named = true;
                    for (auto q : d.elements())
                        if (!q.is(SyntaxKind::PtrOperator))
                            plain = false;
                }
                if (named)
                    pack = false;
                else if (plain)
                    pack = true;
                else
                    return false;
            }
            if (pack && !invented_pack(seq))
                invented_packs.append(seq.index().index());
            parameters.append(seq);
            break;
        }
    }
    return true;
}

uint32_t SemanticAnalysis::invented_parameter_name(SyntaxRef seq) const
{
    std::array<char, 24> spelling;
    int length = snprintf(spelling.data(), sizeof spelling, "auto:%u",
                          seq.index().index());
    return tokens.files.identifiers.intern(spelling.data(),
                                           static_cast<size_t>(length)) +
           1;
}

bool SemanticAnalysis::invented_pack(SyntaxRef seq) const
{
    for (uint32_t k : invented_packs)
        if (k == seq.index().index())
            return true;
    return false;
}

bool SemanticAnalysis::invented_parameter_type(SyntaxRef seq,
                                               QualifiedType &type) const
{
    Optional<sema::Declared> e = lookup(invented_parameter_name(seq));
    if (!e || entity_table[e.value()].kind != Entity::Kind::TypedefName)
        return false;
    type = entity_table[e.value()].type;
    return true;
}

/*
 * [dcl.fct]/4, [temp.deduct]/11: in an instantiation or a substitution,
 * whether the parameter declaration n's type void came from a template
 * argument (its type was dependent in the template: a name bound to an
 * argument, a typename-specifier, a member typedef of a class
 * specialization), so that it is a parameter of type void and not the
 * empty parameter list.
 */
bool SemanticAnalysis::substituted_void(SyntaxRef n)
{
    if (!instantiation_depth && !substituting)
        return false;
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Typename)
            return true;
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        LookupResult found =
            lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
        Optional<sema::Declared> e = found.entity;
        if (!e)
            continue;
        if (entity_table[e].argument_bound)
            return true;
        sema::Scope in = scope_at(entity_table[e].enclosing);
        if (entity_table[e].kind == Entity::Kind::TypedefName &&
            !in.is_global() &&
            entity_table[in].kind == Entity::Kind::ClassType &&
            entity_table[in].instantiation)
            return true;
    }
    return false;
}

} // namespace cplusplus
