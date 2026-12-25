/*
 * decl-specifier.cpp: [dcl.spec] Specifiers, with [dcl.stc], [dcl.fct.spec],
 * [dcl.typedef], [dcl.constexpr], [dcl.constinit], [dcl.inline] (each a
 * keyword) and [dcl.type] with [dcl.type.simple], [dcl.type.elab],
 * [dcl.type.decltype], [dcl.spec.auto]: the type-specifiers.
 *
 *     decl-specifier:
 *         storage-class-specifier
 *         defining-type-specifier
 *         function-specifier
 *         friend
 *         typedef
 *         constexpr
 *         consteval
 *         constinit
 *         inline
 *
 *     decl-specifier-seq:
 *         decl-specifier attribute-specifier-seq_opt
 *         decl-specifier decl-specifier-seq
 */
#include <array>
#include "common/keep-extremum.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{
namespace
{

/* the subclause whose rules a decl-specifier keyword needs, for the ones
   analysis has none for yet */
const char *specifier_subclause(StandardKeyword k)
{
    switch (k) {
    case StandardKeyword::Auto:
        return "dcl.spec.auto";
    case StandardKeyword::Constexpr:
    case StandardKeyword::Consteval:
        return "dcl.constexpr";
    case StandardKeyword::Constinit:
        return "dcl.constinit";
    case StandardKeyword::ThreadLocal:
    case StandardKeyword::Register:
    case StandardKeyword::Mutable:
        return "dcl.stc";
    case StandardKeyword::Virtual:
    case StandardKeyword::Explicit:
        return "dcl.fct.spec";
    case StandardKeyword::Friend:
        return "class.friend";
    case StandardKeyword::Extension:
        return "ext";
    default:
        return "dcl.spec";
    }
}

/* whether the parameter-declaration-clause a parameter's tokens starting at
   first are in follows a ')': the parameters of a parenthesized
   declarator's function type, (*p)(...) */
bool parameters_after_parenthesis(TokenStream &tokens, TokenIndex first)
{
    uint32_t depth = 0;
    for (TokenIndex t = first; t;) {
        t--;
        if (is_operator(tokens[t], PreprocessingOpOrPunc::RightParenthesis) ||
            is_operator(tokens[t], PreprocessingOpOrPunc::RightBracket) ||
            is_operator(tokens[t], PreprocessingOpOrPunc::RightBrace)) {
            depth++;
            continue;
        }
        bool opening =
            is_operator(tokens[t], PreprocessingOpOrPunc::LeftParenthesis) ||
            is_operator(tokens[t], PreprocessingOpOrPunc::LeftBracket) ||
            is_operator(tokens[t], PreprocessingOpOrPunc::LeftBrace);
        if (!opening)
            continue;
        if (depth) {
            depth--;
            continue;
        }
        return t &&
               is_operator(tokens[t], PreprocessingOpOrPunc::LeftParenthesis) &&
               is_operator(tokens[t - 1],
                           PreprocessingOpOrPunc::RightParenthesis);
    }
    return false;
}
} // namespace

/* a class-specifier among the decl-specifiers of seq before its i-th */
bool SemanticAnalysis::class_specifier_before(SyntaxRef seq, uint32_t i) const
{
    for (SyntaxElement part : seq.elements()) {
        if (!i)
            break;
        i--;
        if (part.is(SyntaxKind::ClassSpecifier))
            return true;
    }
    return false;
}

/*
 * [dcl.spec]/1: the decl-specifiers of a declaration (or of a
 * parameter-declaration, when parameter): its type ([dcl.meaning]/4:
 * "First, the decl-specifier-seq determines a type") and the specifiers
 * that apply to the names it declares.
 */
AnalysisResult SemanticAnalysis::decl_specifier_seq(SyntaxRef seq, Specified &s,
                                                    bool parameter)
{
    /* [dcl.spec.auto]/6: "A program that uses a placeholder type in a
       context not explicitly allowed in this subclause is ill-formed": the
       contexts analysed allow it (placeholder_allowed) */
    bool allow_placeholder = placeholder_allowed;
    placeholder_allowed = false;
    /* [dcl.link]/7: this seq is the declaration directly contained in the
       linkage-specification (extern "C++" class C { static int x; }: the
       members' seqs are analysed before this one is finished) */
    bool linkage_direct = linkage_direct_specifiers && !parameter;
    if (linkage_direct)
        linkage_direct_specifiers = false;
    const char *forbidden = placeholder_forbidden;
    placeholder_forbidden = "";
    if (allow_placeholder)
        forbidden = "";
    /* [dcl.spec.auto]/6: a placeholder where none is allowed */
    auto placeholder_not_allowed = [&](TokenIndex at) {
        std::array<char, 160> text;
        snprintf(text.data(), sizeof text,
                 "a placeholder type shall not be used %s", forbidden);
        return ill_formed_at_token(at, text.data(), "dcl.spec.auto");
    };
    SimpleTypeKeywords k;
    Qualifiers cv = cv_none;
    bool explicit_written = false;
    bool explicit_dependent = false;
    unsigned const_ = 0, volatile_ = 0, typedef_ = 0, static_ = 0, extern_ = 0,
             mutable_ = 0, inline_ = 0, constexpr_ = 0, virtual_ = 0,
             friend_ = 0, explicit_ = 0, consteval_ = 0, c11_thread_local = 0,
             atomic_qualifier = 0, constinit_ = 0, thread_local_ = 0,
             register_ = 0, restrict_ = 0;
    TokenIndex register_at = 0;
    /* C++03's auto beside a type: a storage class */
    bool auto_class = false;
    TypeIndex named = 0;
    bool declares_class = false, declares_enumeration = false;
    TokenIndex named_at = 0, duplicate = 0;
    const char *duplicate_spelling = "";
    auto count = [&](unsigned &n, TokenIndex t, const char *spelling) {
        if (n++ && !duplicate) {
            duplicate = t;
            duplicate_spelling = spelling;
        }
    };
    /* a specifier with no rules yet (an attribute after a class-specifier
       may change the class's layout) before any class is defined */
    trailing_class_alignment = 0;
    trailing_class_flags = {};
    GnuAttributeSet vector_attribute;
    bool vector_given = false;
    uint32_t seen = 0;
    for (SyntaxElement c : seq.elements()) {
        uint32_t i = seen++;
        if (c.is_token() ||
            c.is(SyntaxKind::ClassSpecifier,
                 SyntaxKind::ElaboratedTypeSpecifier, SyntaxKind::EnumSpecifier,
                 SyntaxKind::ElaboratedEnumSpecifier,
                 SyntaxKind::SimpleTypeSpecifier, SyntaxKind::TypenameSpecifier,
                 SyntaxKind::SimpleTemplateId, SyntaxKind::DecltypeSpecifier,
                 SyntaxKind::GnuTypeofSpecifier,
                 SyntaxKind::ClangTypeTransformation,
                 SyntaxKind::ClangAtomicTypeSpecifier,
                 SyntaxKind::ClangBitIntTypeSpecifier,
                 SyntaxKind::ClangPackIndexSpecifier,
                 SyntaxKind::PlaceholderTypeSpecifier))
            continue;
        /* [dcl.fct.spec]/2: explicit ( constant-expression ), a conversion
           function's (a constructor's are read in constructor.cpp) */
        if (c.is(SyntaxKind::ExplicitSpecifier) && explicit_allowed) {
            /* [dcl.fct.spec]: one explicit-specifier, whatever its
               value */
            if (explicit_written)
                return ill_formed(c,
                                  "a decl-specifier-seq has at most one "
                                  "explicit-specifier",
                                  "dcl.fct.spec");
            explicit_written = true;
            /* (a dependent one of a class template's member is decided
               where the class is instantiated, whose arguments it then
               names; a member template's, after its own template head, is
               not followed) */
            if (names_dependent_entity(c.first_token(), c.end_token())) {
                TokenIndex before = seq.first_token() - 1;
                PreprocessingOpOrPunc led = PreprocessingOpOrPunc::Count;
                if (tokens[before].kind == TokenKind::OperatorOrPunctuator)
                    led = preprocessing_op_or_punc_primary(
                        tokens[before].op_or_punc);
                /* (a member template's, after its own template head: its
                   specialization decides, as a constructor template's) */
                if (led != PreprocessingOpOrPunc::Semicolon &&
                    led != PreprocessingOpOrPunc::LeftBrace &&
                    led != PreprocessingOpOrPunc::RightBrace &&
                    led != PreprocessingOpOrPunc::Colon)
                    explicit_dependent = true;
                continue;
            }
            bool constant = false, value = false;
            VTRY(er, bool_constant_expression(c, first_element(c.elements(2)),
                                              constant, value));
            if (!constant)
                return ill_formed(c,
                                  "the constant-expression of an "
                                  "explicit-specifier shall be a "
                                  "contextually converted constant "
                                  "expression of type bool",
                                  "dcl.fct.spec");
            if (value)
                count(explicit_, c.first_token(), "explicit");
            continue;
        }
        /* [ext:clang_ext_vector_type] [[clang::ext_vector_type(N)]] after
           the type-specifier: the type is a vector (applied below) */
        if (c.is(SyntaxKind::AttributeSpecifier)) {
            bool is = false;
            VTRY(vr, clang_ext_vector_attribute(c, vector_attribute, is));
            if (is) {
                vector_given = true;
                continue;
            }
        }
        /* an attribute specifier has rules unless a class-specifier is
           among the specifiers */
        bool defines_class = false;
        for (auto child : seq.elements())
            if (child.is(SyntaxKind::ClassSpecifier))
                defines_class = true;
        if (!defines_class && c.is(SyntaxKind::GnuAttributeSpecifier))
            continue;
        /* [ext:gnu_attributes] aligned after the class-specifier's closing
           brace: GCC raises the class's alignment (clang's layout too) */
        /* [ext:microsoft_declspec] clang gives a __declspec after the
           class-specifier's closing brace to the declarators, as one
           before it (with none it is ignored) */
        if (c.is(SyntaxKind::GnuAttributeSpecifier) &&
            syntax_parser.extension_keyword_of(tokens[c.first_token()]) ==
                ExtensionKeyword::Declspec &&
            class_specifier_before(seq, i))
            continue;
        /* [ext:gnu_attributes] typedef __attribute__((aligned(16))) struct
           S { ... } T;: the attribute leads the declaration, so it is the
           typedef-name's */
        bool in_typedef = false;
        for (SyntaxElement part : seq.elements())
            if (part.is(StandardKeyword::Typedef))
                in_typedef = true;
        if (in_typedef && c.is(SyntaxKind::GnuAttributeSpecifier) &&
            !class_specifier_before(seq, i))
            continue;
        if (c.is(SyntaxKind::GnuAttributeSpecifier) &&
            syntax_parser.extension_keyword_of(tokens[c.first_token()]) !=
                ExtensionKeyword::Declspec &&
            class_specifier_before(seq, i)) {
            GnuAttributeSet g;
            VTRY(r, gnu_attribute_specifier(c, g));
            if (!g.gnu_flags.without(GnuFlag::Packed | gnu_visibility_flags) &&
                !g.section && !g.abi_tag && !g.mode && !g.vector_bytes) {
                if (g.aligned > trailing_class_alignment)
                    trailing_class_alignment = static_cast<uint32_t>(g.aligned);
                trailing_class_flags |= g.gnu_flags;
                continue;
            }
        }
        /* the class names the declaration would define are held, as
           hold_names holds its declarators' */
        for (auto spec : seq.elements()) {
            if (!spec.is(SyntaxKind::ClassSpecifier) || !spec.size() ||
                !first_element(spec.elements()).is(SyntaxKind::ClassHead))
                continue;
            auto head = first_element(spec.elements());
            for (SyntaxElement t : head.elements()) {
                if (!t.is_token() ||
                    tokens[t.token()].kind != TokenKind::Identifier)
                    continue;
                uint32_t name = tokens.identifier(t.token());
                Optional<sema::Declared> found = current_scope.bound(name);
                if (found) {
                    entity_table[found.value()].kind = Entity::Kind::None;
                    note_held(found.value());
                } else {
                    sema::Declared made = new_held_name(name, current_scope);
                    entity_table.bind(current_scope, name, made);
                    note_held(made);
                }
                break;
            }
        }
        /* [dcl.align]/2: "the constant-expression shall be an integral
           constant expression" */
        bool alignment = c.is(SyntaxKind::AlignmentSpecifier);
        if (c.is(SyntaxKind::AttributeSpecifierSeq))
            for (auto child : c.elements())
                if (child.is(SyntaxKind::AlignmentSpecifier))
                    alignment = true;
        if (alignment)
            return not_supported_because(
                c, "dcl.align",
                "an alignment specifier among these specifiers");
        /* [dcl.fct.spec]/3-4 of an explicit-specifier where analysis
           has no rules for the declaration (a constructor's not read as
           one): at most one, and a constant condition */
        if (c.is(SyntaxKind::ExplicitSpecifier)) {
            unsigned explicits = 0;
            for (SyntaxElement other : seq.elements())
                if (other.is(SyntaxKind::ExplicitSpecifier) ||
                    (other.is_token() && other.is(StandardKeyword::Explicit)))
                    explicits++;
            if (explicits > 1)
                return ill_formed(c,
                                  "a decl-specifier-seq has at most one "
                                  "explicit-specifier",
                                  "dcl.fct.spec");
            if (!names_dependent_entity(c.first_token(), c.end_token())) {
                bool constant = false, value = false;
                VTRY(er, bool_constant_expression(
                             c, first_element(c.elements(2)), constant, value));
                if (!constant)
                    return ill_formed(c,
                                      "the constant-expression of an "
                                      "explicit-specifier shall be a "
                                      "contextually converted constant "
                                      "expression of type bool",
                                      "dcl.fct.spec");
            }
        }
        return not_supported_because(
            c, syntax_kind_subclause(SyntaxRef(c.index()).kind()),
            "a specifier that names no analysed type");
    }
    uint32_t index = 0;
    for (SyntaxElement c : seq.elements()) {
        uint32_t i = index++;
        if (!c.is_token()) {
            /* [dcl.type.class]... a class-specifier or an
               elaborated-type-specifier: the class is the type */
            TypeIndex class_type = 0;
            AnalysisResult r{};
            if (c.is(SyntaxKind::ClassSpecifier))
                r = class_specifier(c, class_type);
            else if (c.is(SyntaxKind::ElaboratedTypeSpecifier))
                r = elaborated_type_specifier(c, class_type);
            else if (c.is(SyntaxKind::EnumSpecifier)) {
                r = enum_specifier(c, class_type);
                declares_enumeration = true;
            } else if (c.is(SyntaxKind::ElaboratedEnumSpecifier))
                r = elaborated_enum_specifier(c,
                                              ElaboratedEnumUse::TypeSpecifier)
                        .into(class_type);
            else if (c.is(SyntaxKind::SimpleTemplateId)) {
                Qualifiers named_cv = cv_none;
                r = template_type(c, {}, false, class_type, named_cv);
                cv |= named_cv;
            } else if (c.is(SyntaxKind::SimpleTypeSpecifier)) {
                QualifiedType qualified;
                r = qualified_type_name(c, allow_placeholder).into(qualified);
                if (r == AnalysisResult::WellFormed) {
                    class_type = qualified.unqualified();
                    cv |= qualified.cv();
                }
            } else if (c.is(SyntaxKind::TypenameSpecifier)) {
                Qualifiers named_cv = cv_none;
                r = typename_type(c, class_type, named_cv);
                cv |= named_cv;
            } else if (c.is(SyntaxKind::DecltypeSpecifier)) {
                /* [dcl.type.decltype] */
                QualifiedType denoted;
                r = decltype_type(c, denoted);
                class_type = denoted.unqualified();
                cv |= denoted.cv();
            } else if (c.is(SyntaxKind::GnuTypeofSpecifier)) {
                /* [ext:gnu_typeof] */
                QualifiedType denoted;
                r = gnu_typeof_type(c, denoted);
                class_type = denoted.unqualified();
                cv |= denoted.cv();
            } else if (c.is(SyntaxKind::ClangTypeTransformation)) {
                /* [ext:clang_type_traits] */
                QualifiedType denoted;
                r = clang_type_transformation(c, denoted);
                class_type = denoted.unqualified();
                cv |= denoted.cv();
            } else if (c.is(SyntaxKind::ClangAtomicTypeSpecifier)) {
                /* [ext:clang_atomic] */
                QualifiedType denoted;
                r = clang_atomic_type(c, denoted);
                class_type = denoted.unqualified();
            } else if (c.is(SyntaxKind::ClangBitIntTypeSpecifier)) {
                /* [ext:clang_bit_int] */
                QualifiedType denoted;
                bool unsigned_bit_int = k.unsigned_ == 1 && !k.signed_;
                if (k.unsigned_ + k.signed_ == 1 && !k.short_ && !k.long_ &&
                    !k.char_ && !k.int_)
                    k.unsigned_ = k.signed_ = 0; /* the _BitInt's own */
                else
                    unsigned_bit_int = false;
                r = clang_bit_int_type(c, unsigned_bit_int, denoted);
                class_type = denoted.unqualified();
            } else if (c.is(SyntaxKind::ClangPackIndexSpecifier)) {
                /* [ext:clang_pack_indexing] */
                QualifiedType denoted;
                Qualifiers named_cv = cv_none;
                r = pack_index_type(c, denoted, named_cv);
                class_type = denoted.unqualified();
                cv |= named_cv;
            } else if (c.is(SyntaxKind::PlaceholderTypeSpecifier)) {
                /* [dcl.spec.auto]: decltype(auto); a type-constraint is
                   [temp.param]'s */
                QualifiedType invented;
                if (parameter && invented_parameter_type(seq, invented)) {
                    /* [dcl.fct]/22: C auto's invented template-parameter */
                    class_type = invented.unqualified();
                    cv |= invented.cv();
                    r = AnalysisResult::WellFormed;
                } else {
                    /* [dcl.spec.auto]/1: type-constraint_opt auto,
                       type-constraint_opt decltype(auto); a type-constraint
                       of a concept-name alone, C<U> ([temp.param]/4) */
                    uint32_t named_concept = 0;
                    SyntaxElement final_part = last_element(c.elements());
                    if (first_element(c.elements())
                            .is(SyntaxKind::TypeConstraint)) {
                        /* [temp.param]/4: C<A...> or a qualified name; its
                           concept is looked up when the constraint is
                           checked (type_constraint_satisfied) */
                        /* [temp.variadic]/7: a parameter pack named in
                           the type-constraint's arguments shall be
                           expanded there (clang: "unexpanded parameter
                           pack"): refused, not analysed */
                        for (TokenIndex t =
                                 first_element(c.elements()).first_token();
                             t < first_element(c.elements()).end_token(); t++) {
                            if (tokens[t].kind != TokenKind::Identifier)
                                continue;
                            Optional<sema::Declared> named_parameter =
                                lookup_unqualified(tokens.identifier(t),
                                                   LookupFilter::Any)
                                    .entity;
                            if (!named_parameter)
                                continue;
                            const struct Type &pt =
                                type_table[entity_table[named_parameter]
                                               .type.unqualified()];
                            if (pt.kind != Type::Kind::TemplateParameter ||
                                !entity_table[pt.entity].template_record ||
                                entity_table[pt.entity]
                                        .template_record.index() >=
                                    function_templates.size())
                                continue;
                            uint32_t position =
                                function_templates[entity_table[pt.entity]
                                                       .template_record]
                                    .first_parameter +
                                static_cast<uint32_t>(
                                    entity_table[pt.entity].value);
                            if (position < template_parameter_nodes.size() &&
                                template_parameter_is_pack(position) &&
                                !(t + 1 <
                                      first_element(c.elements()).end_token() &&
                                  tokens[t + 1].kind ==
                                      TokenKind::OperatorOrPunctuator &&
                                  tokens[t + 1].op_or_punc ==
                                      PreprocessingOpOrPunc::Ellipsis))
                                return not_supported_because(
                                    first_element(c.elements()),
                                    "temp.variadic",
                                    "a template parameter pack named in a "
                                    "type-constraint and not expanded");
                        }
                        PlaceholderConstraintEntry entry;
                        entry.constraint = first_element(c.elements());
                        if (first_element(c.elements()).size() == 1 &&
                            first_element(
                                first_element(c.elements()).elements())
                                .is_token())
                            entry.named = constraint_concept(
                                current_scope,
                                first_element(
                                    first_element(c.elements()).elements())
                                    .token());
                        placeholder_constraints.append(entry);
                        named_concept = placeholder_constraints.size();
                    }
                    bool decltype_auto =
                        !final_part.is_token() ||
                        final_part.keyword() != StandardKeyword::Auto;
                    if (!allow_placeholder && forbidden[0])
                        return placeholder_not_allowed(
                            final_part.first_token());
                    /* [ext:clang_later_edition_features] decltype(auto) is accepted before C++14
                       as an extension (-Wc++14-extensions) */
                    bool extension = decltype_auto && !named_concept;
                    if (!allow_placeholder ||
                        (!extension &&
                         !tokens.files.behavior.has(
                             LanguageFeature::ReturnTypeDeduction)))
                        return not_supported_because(
                            seq, "dcl.spec.auto",
                            "a constrained or decltype(auto) placeholder here "
                            "or before C++14");
                    class_type = placeholder_type(decltype_auto, named_concept)
                                     .unqualified();
                    r = AnalysisResult::WellFormed;
                }
            } else if (c.is(SyntaxKind::GnuAttributeSpecifier)) {
                /* (after a class-specifier: the class's alignment, taken
                   above; a __declspec there is the declarators') */
                if (class_specifier_before(seq, i) &&
                    syntax_parser.extension_keyword_of(
                        tokens[c.first_token()]) != ExtensionKeyword::Declspec)
                    continue;
                /* [ext:gnu_attributes] a decl-specifier: it applies to
                   the declaration */
                bool outer = s.vector_size_allowed;
                s.vector_size_allowed = true;
                r = gnu_attribute_specifier(c, s);
                s.vector_size_allowed = outer;
                if (r != AnalysisResult::WellFormed)
                    return r;
                continue;
            } else if ((vector_given && c.is(SyntaxKind::AttributeSpecifier)) ||
                       (explicit_allowed &&
                        c.is(SyntaxKind::ExplicitSpecifier))) {
                /* (analysed above) */
                continue;
            } else
                return not_supported_because(
                    c, syntax_kind_subclause(SyntaxRef(c.index()).kind()),
                    "an unexpected node in a decl-specifier-seq");
            if (r != AnalysisResult::WellFormed)
                return r;
            if (named || !k.first)
                k.first = c.first_token();
            if (named)
                k.alone++;
            named = class_type;
            named_at = c.first_token();
            if (!c.is(SyntaxKind::SimpleTypeSpecifier,
                      SyntaxKind::SimpleTemplateId,
                      SyntaxKind::TypenameSpecifier,
                      SyntaxKind::DecltypeSpecifier,
                      SyntaxKind::GnuTypeofSpecifier,
                      SyntaxKind::ClangTypeTransformation,
                      SyntaxKind::ClangAtomicTypeSpecifier,
                      SyntaxKind::ClangBitIntTypeSpecifier,
                      SyntaxKind::ClangPackIndexSpecifier,
                      SyntaxKind::PlaceholderTypeSpecifier))
                declares_class = true;
            continue;
        }
        TokenIndex t = c.token();
        const Token &tok = tokens[t];
        if (tok.kind == TokenKind::Identifier) {
            /* a type-name ([dcl.type.simple]/1), found by unqualified
               lookup ([basic.lookup.unqual]) */
            LookupResult found =
                lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
            if (reanalysing_member_declarator && found.entity &&
                entity_table[found.entity].kind != Entity::Kind::ClassType &&
                entity_table[found.entity].kind != Entity::Kind::Enumeration &&
                entity_table[found.entity].kind != Entity::Kind::TypedefName)
                found = lookup_unqualified(tokens.identifier(t),
                                           LookupFilter::Types);
            if (found.ambiguous)
                return ill_formed_at_token(
                    t,
                    "a name found in two different namespaces whose "
                    "declarations do not declare the same entity is "
                    "ill-formed",
                    "namespace.udir");
            Optional<sema::Declared> e = found.entity;
            /* [class.access.base]/5: a member of a base class found in
               the scope of class N (an injected-class-name, [class.pre]/2,
               a public member of its class) is named in N */
            if (e && found.naming_class) {
                VTRY(r, base_member_type_access(t, e.value(), found));
            }
            if (e && (entity_table[e].kind == Entity::Kind::ClassType ||
                      entity_table[e].kind == Entity::Kind::Enumeration ||
                      entity_table[e].kind == Entity::Kind::TypedefName))
                used(t, index_of(e));
            if (e && (entity_table[e].kind == Entity::Kind::ClassType ||
                      entity_table[e].kind == Entity::Kind::Enumeration)) {
                /* [class.name]/1: a class-name; [dcl.enum]/1: an
                   enum-name */
                if (named || !k.first)
                    k.first = t;
                if (named)
                    k.alone++;
                named = entity_table[e].type.unqualified();
                s.typedef_aligned =
                    entity_table[e].details().self_typedef_alignment;
                named_at = t;
                continue;
            }
            if (!e || entity_table[e].kind != Entity::Kind::TypedefName) {
                Optional<sema::Declared> cand = e;
                if (!cand)
                    cand = found.unknown_entity;
                if (allow_placeholder && cand &&
                    class_template_for_deduction(cand)) {
                    if (named || !k.first)
                        k.first = t;
                    if (named)
                        k.alone++;
                    named = class_placeholder_type(cand.value()).unqualified();
                    named_at = t;
                    continue;
                }
                /* an alias template whose arguments are all defaulted,
                   written without them (V8's SimdShuffle::ShuffleArray) */
                if (cand) {
                    TypeIndex aliased{};
                    AnalysisResult defaulted = AnalysisResult::WellFormed;
                    if (alias_template_defaulted(seq, cand.value(), aliased,
                                                 defaulted)) {
                        if (defaulted != AnalysisResult::WellFormed)
                            return defaulted;
                        if (named || !k.first)
                            k.first = t;
                        if (named)
                            k.alone++;
                        named = aliased;
                        named_at = t;
                        continue;
                    }
                }
                /* [temp.names]/1, [dcl.type.class.deduct]/2: a class
                   template's name is a type only with its
                   template-argument-list, or as a placeholder where
                   deduction is allowed (clang's "use of class template
                   requires template arguments") */
                bool alias_without_arguments = cand &&
                                               alias_template_of(cand) &&
                                               tokens.files.behavior.edition <
                                                   StandardEdition::Cplusplus20;
                if (cand &&
                    (alias_without_arguments ||
                     (!allow_placeholder && class_template_of(cand))) &&
                    type_argument_expected(t))
                    return ill_formed_at_token(t,
                                               "a class template's name is "
                                               "no type without its "
                                               "template arguments",
                                               "temp.names");
                Optional<sema::Declared> unknown = e;
                /* [basic.scope.pdecl]/3: an alias is declared after its
                   defining-type-id: using T = T; names nothing */
                if (!unknown && !found.unknown && !found.ambiguous &&
                    declaring_alias &&
                    declaring_alias == tokens.identifier(t) &&
                    !instantiation_depth && !substituting)
                    return ill_formed_at_token(t, "unknown type name",
                                               "basic.scope.pdecl");
                if (!unknown) {
                    AnalysisResult r = not_supported(
                        seq,
                        unknown_name_subclause(found, "basic.lookup.unqual"));
                    name_lookup_detail(t, found);
                    return r;
                }
                return not_supported_because(
                    seq, unknown_name_subclause(unknown, "basic.lookup.unqual"),
                    "a name that names no type");
            }
            if (named || !k.first)
                k.first = t;
            if (named)
                k.alone++;
            named = entity_table[e].type.unqualified();
            cv |= entity_table[e].type.cv();
            s.typedef_aligned = entity_table[e].details().alignment;
            named_at = t;
            continue;
        }
        /* [ext:clang_nullability]: no effect on the type (checked below) */
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Nullability) {
            /* (the calling conventions share the keyword kind: they
               start with __ or one _ and a letter, nullability's with _
               and a capital) */
            OwnedBuffer word;
            tokens.spelling(t, word.get());
            if (word.size() > 2 && word.data()[0] == '_' &&
                word.data()[1] >= 'A' && word.data()[1] <= 'Z')
                s.nullability = true;
            continue;
        }
        /* [ext:microsoft_unaligned] a cv-qualifier of the type */
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Unaligned) {
            cv |= cv_unaligned;
            continue;
        }
        /* [ext:gnu_restrict] __restrict among the decl-specifiers: C's
           restrict on the type they name (applied below) */
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Restrict) {
            restrict_++;
            continue;
        }
        /* [ext:clang_atomic] _Atomic without (: the qualifier */
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Atomic) {
            count(atomic_qualifier, t, "_Atomic");
            continue;
        }
        /* [ext:clang_c11_thread_local] */
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::C11ThreadLocal) {
            count(c11_thread_local, t, "_Thread_local");
            continue;
        }
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Complex) {
            /* [ext:gnu_complex] */
            if (!k.first)
                k.first = t;
            k.complex++;
            continue;
        }
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Float128) {
            /* [ext:gnu_float128] */
            if (!k.first)
                k.first = t;
            k.float128++;
            continue;
        }
        if (syntax_parser.extension_keyword_of(tok) ==
                ExtensionKeyword::Float16 ||
            syntax_parser.extension_keyword_of(tok) ==
                ExtensionKeyword::Bfloat16) {
            /* [ext:clang_float16] */
            if (!k.first)
                k.first = t;
            if (syntax_parser.extension_keyword_of(tok) ==
                ExtensionKeyword::Float16)
                k.float16++;
            else
                k.bfloat16++;
            continue;
        }
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Int64) {
            /* [ext:microsoft_type_keywords] long long */
            if (!k.first)
                k.first = t;
            k.long_ += 2;
            continue;
        }
        if (syntax_parser.extension_keyword_of(tok) ==
            ExtensionKeyword::Int128) {
            /* [ext:gnu_int128] */
            if (!k.first)
                k.first = t;
            k.int128++;
            continue;
        }
        StandardKeyword kw = syntax_parser.keyword_of(tok);
        if (!k.first && kw != StandardKeyword::Const &&
            kw != StandardKeyword::Volatile && kw != StandardKeyword::Typedef &&
            kw != StandardKeyword::Static && kw != StandardKeyword::Extern &&
            kw != StandardKeyword::Mutable && kw != StandardKeyword::Register &&
            kw != StandardKeyword::Inline && kw != StandardKeyword::Virtual &&
            kw != StandardKeyword::Explicit &&
            kw != StandardKeyword::Constexpr &&
            kw != StandardKeyword::Consteval)
            k.first = t;
        switch (kw) {
        case StandardKeyword::Const:
            count(const_, t, "const");
            cv |= cv_const;
            break;
        case StandardKeyword::Volatile:
            count(volatile_, t, "volatile");
            cv |= cv_volatile;
            break;
        case StandardKeyword::Signed:
            count(k.signed_, t, "signed");
            break;
        case StandardKeyword::Unsigned:
            count(k.unsigned_, t, "unsigned");
            break;
        case StandardKeyword::Short:
            count(k.short_, t, "short");
            break;
        case StandardKeyword::Long:
            k.long_++;
            break;
        case StandardKeyword::Char:
            k.char_++;
            break;
        case StandardKeyword::Int:
            k.int_++;
            break;
        case StandardKeyword::Double:
            k.double_++;
            break;
        case StandardKeyword::Bool:
            k.alone++;
            k.alone_type = FundamentalType::Bool;
            break;
        case StandardKeyword::Float:
            k.alone++;
            k.alone_type = FundamentalType::Float;
            break;
        case StandardKeyword::Void:
            k.alone++;
            k.alone_type = FundamentalType::Void;
            break;
        case StandardKeyword::WcharT:
            k.alone++;
            k.alone_type = FundamentalType::WcharT;
            break;
        case StandardKeyword::Char8T:
            k.alone++;
            k.alone_type = FundamentalType::Char8T;
            break;
        case StandardKeyword::Char16T:
            k.alone++;
            k.alone_type = FundamentalType::Char16T;
            break;
        case StandardKeyword::Char32T:
            k.alone++;
            k.alone_type = FundamentalType::Char32T;
            break;
        case StandardKeyword::Typedef:
            count(typedef_, t, "typedef");
            break;
        case StandardKeyword::Static:
            count(static_, t, "static");
            break;
        case StandardKeyword::Extern:
            count(extern_, t, "extern");
            break;
        case StandardKeyword::Mutable:
            /* [dcl.stc]/8: "The mutable specifier shall appear only in the
               declaration of a non-static data member": analysed on a
               member-declaration's decl-specifier-seq (member_declarator) */
            if (!mutable_allowed)
                return ill_formed_at_token(
                    t, "'mutable' can only be applied to member variables",
                    "dcl.stc");
            count(mutable_, t, "mutable");
            break;
        case StandardKeyword::Register:
            count(register_, t, "register");
            register_at = t;
            break;
        case StandardKeyword::Inline:
            count(inline_, t, "inline");
            break;
        case StandardKeyword::Constexpr:
            count(constexpr_, t, "constexpr");
            break;
        case StandardKeyword::Consteval:
            /* [dcl.constexpr]/2: "The consteval specifier shall be applied
               only to the declaration of a function or function template";
               an immediate function is a constexpr function */
            count(consteval_, t, "consteval");
            break;
        case StandardKeyword::Constinit:
            /* [dcl.constinit]/1: applied only to a variable with static or
               thread storage duration (simple_declaration) */
            count(constinit_, t, "constinit");
            break;
        case StandardKeyword::ThreadLocal:
            /* [dcl.stc]/3: only on a variable, a structured binding or a
               static data member (simple_declaration, member_declarator) */
            count(thread_local_, t, "thread_local");
            break;
        case StandardKeyword::Virtual:
            /* [dcl.fct.spec]/2: "The virtual specifier shall be used only
               in the initial declaration of a non-static member
               function": analysed on a member-declaration
               (member_declarator) */
            if (!virtual_allowed)
                return ill_formed(seq,
                                  "the virtual specifier shall be used only "
                                  "in the initial declaration of a "
                                  "non-static member function",
                                  specifier_subclause(kw));
            count(virtual_, t, "virtual");
            break;
        case StandardKeyword::Auto: {
            /* [dcl.fct]/22: a generic parameter type placeholder, the type
               of its invented template-parameter */
            QualifiedType invented;
            if (parameter && invented_parameter_type(seq, invented)) {
                if (named)
                    k.alone++;
                named = invented.unqualified();
                cv |= invented.cv();
                named_at = t;
                break;
            }
            /* [dcl.spec.auto]/1: a placeholder-type-specifier; where the
               context does not take one, the detail says which */
            if (!allow_placeholder && forbidden[0])
                return placeholder_not_allowed(t);
            /* [dcl.spec.auto]/3: a placeholder in a parameter-declaration
               is one of a function declaration's or a lambda's (whose
               parameters invented_parameter_type has): not of the function
               type of a pointer or a reference, (*p)(auto) ([impl.clang]
               "'auto' not allowed in function prototype that is not a
               function declaration") */
            if (!allow_placeholder && parameter &&
                parameters_after_parenthesis(tokens, seq.first_token()))
                return ill_formed_at_token(
                    t,
                    "a placeholder type in a parameter of a function type "
                    "that is not a function declaration's",
                    "dcl.spec.auto");
            if (!allow_placeholder) {
                const char *context = "in a declaration that takes none";
                if (parameter)
                    context = "in a parameter-declaration";
                else if (seq.is(SyntaxKind::TypeSpecifierSeq))
                    context = "in a type-id";
                return not_supported_because(seq, specifier_subclause(kw),
                                             context);
            }
            if (!tokens.files.behavior.has(
                    LanguageFeature::AutoTypeSpecifier)) {
                /* [ext.clang] before C++11: auto with no other type
                   specifier is the placeholder, as [dcl.spec.auto]/1;
                   with one it is [dcl.stc]'s (C++03) storage class */
                bool other_type = false;
                for (auto child : seq.elements()) {
                    if (!child.is_token()) {
                        if (!child.is(SyntaxKind::GnuAttributeSpecifier,
                                      SyntaxKind::AttributeSpecifierSeq))
                            other_type = true;
                        continue;
                    }
                    const Token &o = tokens[child.token()];
                    if (o.kind == TokenKind::Identifier ||
                        is_simple_type_keyword(syntax_parser.keyword_of(o)))
                        other_type = true;
                }
                /* (C++03 [dcl.stc]/2: in a block it declares an object
                   of automatic storage duration, which it has anyway) */
                if (other_type && at_block_scope()) {
                    auto_class = true;
                    break;
                }
                if (other_type)
                    return ill_formed(seq,
                                      "auto as a storage class before C++11",
                                      specifier_subclause(kw));
            }
            if (named)
                k.alone++;
            named = placeholder_type(false).unqualified();
            named_at = t;
            break;
        }
        case StandardKeyword::Explicit:
            /* [dcl.fct.spec]/3: "An explicit-specifier shall be used only
               in the declaration of a constructor or conversion function
               within its class definition" */
            if (!explicit_allowed)
                return ill_formed(
                    seq,
                    "explicit outside a constructor or conversion function",
                    specifier_subclause(kw));
            /* (explicit(false) is one too, though it counts nothing) */
            if (explicit_written && !explicit_)
                return ill_formed_at_token(t,
                                           "a decl-specifier-seq has at most "
                                           "one explicit-specifier",
                                           "dcl.fct.spec");
            explicit_written = true;
            count(explicit_, t, "explicit");
            break;
        case StandardKeyword::Friend:
            if (!friend_allowed)
                return not_supported_because(
                    seq, specifier_subclause(kw),
                    "friend where no friend declaration is taken");
            count(friend_, t, "friend");
            break;
        default:
            return not_supported_because(
                seq, specifier_subclause(kw),
                "a specifier keyword with no rules here");
        }
    }
    /* [dcl.spec]/2: "At most one of the constexpr, consteval, and
       constinit keywords shall appear in a decl-specifier-seq." */
    if ((constexpr_ && consteval_) ||
        (constinit_ && (constexpr_ || consteval_)))
        return ill_formed(seq,
                          "at most one of the constexpr, consteval, and "
                          "constinit keywords shall appear in a "
                          "decl-specifier-seq",
                          "dcl.spec");
    constexpr_ += consteval_;
    if (linkage_direct) {
        /* [dcl.link]/7: "A declaration directly contained in a
           linkage-specification is treated as if it contains the extern
           specifier ... Such a declaration shall not specify a storage
           class." */
        if (static_ || extern_ || register_ || mutable_ || thread_local_ ||
            c11_thread_local)
            return ill_formed(seq,
                              "a declaration directly contained in a "
                              "linkage-specification shall not specify a "
                              "storage class",
                              "dcl.link");
    }
    if (parameter) {
        /* [dcl.typedef]/1: typedef "shall not be used in the
           decl-specifier-seq of a parameter-declaration" */
        if (typedef_)
            return ill_formed(seq,
                              "the typedef specifier shall not be used in the "
                              "decl-specifier-seq of a parameter-declaration",
                              "dcl.typedef");
        /* [dcl.stc]/4: "nor any static function parameters" */
        if (static_)
            return ill_formed(seq, "there can be no static function parameters",
                              "dcl.stc");
        /* [dcl.stc]/5: "The extern specifier shall not be used in the
           declaration of a class member or function parameter." */
        if (extern_)
            return ill_formed(seq,
                              "the extern specifier shall not be used in the "
                              "declaration of a function parameter",
                              "dcl.stc");
        /* [dcl.stc]/3: thread_local "shall be applied only to the
           declaration of a variable of namespace or block scope, ..., or
           to the declaration of a static data member" ([ext:clang_c11_
           thread_local] _Thread_local alike) */
        if (c11_thread_local || thread_local_)
            return ill_formed(seq,
                              "the thread_local specifier shall be applied "
                              "only to a variable of namespace or block "
                              "scope or a static data member",
                              "dcl.stc");
        /* [dcl.inline]/4: "The inline specifier shall not appear on ... the
           declaration of a function parameter." */
        if (inline_)
            return ill_formed(seq,
                              "the inline specifier shall not appear on the "
                              "declaration of a function parameter",
                              "dcl.inline");
        /* [dcl.constexpr]/1: constexpr "shall be applied only to the
           definition of a variable or variable template or the declaration
           of a function or function template" (consteval alike, /2) */
        if (constexpr_)
            return ill_formed(seq,
                              "the constexpr specifier shall be applied only "
                              "to the definition of a variable or variable "
                              "template or the declaration of a function or "
                              "function template",
                              "dcl.constexpr");
        /* [dcl.constinit]/1: "applied only to a declaration of a variable
           with static or thread storage duration" */
        if (constinit_)
            return ill_formed(seq,
                              "the constinit specifier shall be applied only "
                              "to a declaration of a variable with static or "
                              "thread storage duration",
                              "dcl.constinit");
    }
    /* [dcl.stc]/1: "At most one storage-class-specifier shall appear in a
       given decl-specifier-seq, except that thread_local may appear with
       static or extern." */
    if ((static_ && extern_) ||
        (register_ && (static_ || extern_ || mutable_ || c11_thread_local ||
                       thread_local_)) ||
        (mutable_ &&
         (static_ || extern_ || c11_thread_local || thread_local_)) ||
        (c11_thread_local && thread_local_) ||
        (auto_class && (static_ || extern_ || register_ || mutable_ ||
                        typedef_ || c11_thread_local || thread_local_)))
        return ill_formed(seq,
                          "at most one storage-class-specifier shall appear "
                          "in a given decl-specifier-seq",
                          "dcl.stc");
    s.auto_storage = auto_class;
    /* [dcl.stc]/3: "When thread_local is applied to a variable of block
       scope the storage-class-specifier static is implied if no other
       storage-class-specifier appears in the decl-specifier-seq." */
    if (thread_local_ && !static_ && !extern_ && at_block_scope() &&
        entity_table[current_scope].kind != Entity::Kind::ClassType)
        static_ = 1;
    /* [dcl.stc]/1: "If a storage-class-specifier appears in a
       decl-specifier-seq, there can be no typedef specifier in the same
       decl-specifier-seq" */
    if (typedef_ && (static_ || extern_ || mutable_ || register_ ||
                     c11_thread_local || thread_local_))
        return ill_formed(seq,
                          "if a storage-class-specifier appears in a "
                          "decl-specifier-seq, there can be no typedef "
                          "specifier in the same decl-specifier-seq",
                          "dcl.stc");
    /* [dcl.typedef]/1: "The typedef specifier shall not be combined in a
       decl-specifier-seq with any other kind of specifier except a
       defining-type-specifier" */
    if (typedef_ && inline_)
        return ill_formed(seq,
                          "the typedef specifier shall not be combined in a "
                          "decl-specifier-seq with any other kind of "
                          "specifier except a defining-type-specifier",
                          "dcl.typedef");
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only to
       the definition of a variable or variable template or the declaration
       of a function or function template." */
    if (typedef_ && constexpr_)
        return ill_formed(seq,
                          "the constexpr specifier shall be applied only to "
                          "the definition of a variable or the declaration "
                          "of a function",
                          "dcl.constexpr");
    /* [diff.cpp14.dcl.dcl]/1: register was a storage class of block variables
       and parameters, deprecated; C++17 removed it ([impl.clang] an error by
       default, a warning before) */
    if (register_) {
        if (!parameter &&
            entity_table[current_scope].kind == Entity::Kind::ClassType)
            return ill_formed_at_token(
                register_at,
                "register shall not appear in the declaration of a member",
                "dcl.stc");
        DiagnosticId id = DiagnosticId::SemaRemovedRegister;
        if (tokens.files.behavior.has(LanguageFeature::RegisterStorageClass))
            id = DiagnosticId::SemaDeprecatedRegister;
        VTRY(r, extension_used(id, register_at, "register"));
    }
    TypeIndex type = 0;
    bool keywords = k.signed_ || k.unsigned_ || k.short_ || k.long_ ||
                    k.char_ || k.int_ || k.double_ || k.int128 || k.float128 ||
                    k.float16 || k.bfloat16 || k.complex ||
                    k.alone_type != FundamentalType::None;
    if (named && keywords)
        /* [dcl.type]/2: "As a general rule, at most one
           defining-type-specifier is allowed in the complete
           decl-specifier-seq of a declaration" */
        return ill_formed_at_token(named_at,
                                   "at most one defining-type-specifier is "
                                   "allowed in the complete decl-specifier-seq "
                                   "of a declaration",
                                   "dcl.type");
    if (named && k.alone)
        return ill_formed_at_token(named_at,
                                   "at most one defining-type-specifier is "
                                   "allowed in the complete decl-specifier-seq "
                                   "of a declaration",
                                   "dcl.type");
    if (named) {
        type = named;
    } else if (keywords) {
        /* (one repeated, warned of below, says nothing more) */
        for (unsigned *n : {&k.signed_, &k.unsigned_, &k.short_})
            common::keep_min(*n, 1u);
        VTRY(r, simple_type(seq, k, type));
    }
    /* [dcl.spec]/2: "Each decl-specifier shall appear at most once in a
       complete decl-specifier-seq, except that long may appear twice." */
    if (duplicate) {
        VTRY(r, extension_used(DiagnosticId::SemaDuplicateSpecifier, duplicate,
                               duplicate_spelling));
    }
    s.has_type = type != 0;
    s.declares_class = declares_class;
    s.declares_enumeration = declares_enumeration;
    s.typedef_ = typedef_;
    s.static_ = static_;
    s.register_ = register_ != 0;
    s.extern_ = extern_;
    /* [basic.stc.thread]: thread_local's thread storage duration is
       _Thread_local's (the entity's c11_thread_local) */
    s.thread_keyword = c11_thread_local != 0 || thread_local_ != 0;
    s.c11_thread_local = s.thread_keyword || s.gnu_flags.has(GnuFlag::MsThread);
    s.cxx_thread_local = thread_local_ != 0;
    s.constinit_ = constinit_ != 0;
    s.mutable_ = mutable_ != 0;
    s.inline_ = inline_;
    s.virtual_ = virtual_ != 0;
    s.friend_ = friend_ != 0;
    s.explicit_ = explicit_ != 0;
    s.explicit_dependent = explicit_dependent;
    s.constexpr_ = constexpr_;
    s.consteval_ = consteval_;
    /* [ext:clang_atomic] C's _Atomic qualifier: the type the specifiers
       name made atomic, as _Atomic(T) (C23 6.7.4.1/3 "The type modified by
       the _Atomic qualifier shall not be an array type or a function
       type"); other cv-qualifiers stay on the atomic type */
    if (atomic_qualifier && type) {
        Type::Kind k2 = type_table[type].kind;
        if (k2 == Type::Kind::Array || k2 == Type::Kind::Function ||
            k2 == Type::Kind::Atomic)
            return ill_formed(seq,
                              "_Atomic cannot be applied to an array, "
                              "function or atomic type",
                              "ext.clang");
        /* clang: "'_Atomic' qualifier on reference type ... has no
           effect" */
        if (k2 != Type::Kind::LvalueReference &&
            k2 != Type::Kind::RvalueReference) {
            VTRY(r,
                 atomic_value_check(seq, QualifiedType::make(type, cv_none)));
            type = type_table.atomic_of(QualifiedType::make(type, cv_none));
        }
    } else if (atomic_qualifier) {
        return not_supported_because(seq, "ext.clang",
                                     "_Atomic with no type to apply to");
    }
    if (s.vector_bytes) {
        /* [ext:gnu_vector_size] a dependent or placeholder element type has
           no vector yet */
        if (!type || type_table[type].kind != Type::Kind::Fundamental)
            return not_supported_because(
                seq, "ext.gnu",
                "a vector_size attribute among the decl-specifiers of a type "
                "that is no fundamental type");
        QualifiedType vector = QualifiedType::make(type, cv_none);
        VTRY(r, gnu_vector_type(seq, s.vector_bytes, vector));
        type = vector.unqualified();
        s.vector_bytes = 0;
    }
    if (vector_given) {
        /* [ext:clang_ext_vector_type] the attribute appertains to the type
           the specifiers before it determine ([dcl.spec]/1) */
        if (!type)
            return not_supported_because(seq, "ext.clang",
                                         "an ext_vector_type attribute with "
                                         "no type to apply to");
        QualifiedType vector = QualifiedType::make(type, cv_none);
        VTRY(r, clang_ext_vector_type(seq, vector_attribute, vector));
        type = vector.unqualified();
    }
    if (restrict_ && type) {
        /* [ext:gnu_restrict] C11 6.7.3/2: restrict qualifies a pointer
           type only; a reference keeps no qualifier (GCC's restricted
           reference); a dependent type is checked in its specializations,
           where clang's "restrict requires a pointer or reference" is
           also a substitution failure */
        Type::Kind k2 = type_table[type].kind;
        bool dependent =
            depends_on_template_parameter(QualifiedType::make(type, cv_none));
        /* [impl.clang] a function type substituted for a dependent one
           drops the qualifier (add_restrict<int()>::type is int()) */
        bool substituted_function =
            k2 == Type::Kind::Function && (instantiation_depth || substituting);
        if (k2 == Type::Kind::Pointer)
            cv |= cv_restrict;
        else if (k2 != Type::Kind::LvalueReference &&
                 k2 != Type::Kind::RvalueReference && !dependent &&
                 !substituted_function)
            return ill_formed(seq, "restrict requires a pointer or reference",
                              "ext.gnu");
    } else if (restrict_) {
        return not_supported_because(seq, "ext.gnu",
                                     "__restrict with no type to apply to");
    }
    if (type)
        s.type = add_cv(QualifiedType::make(type, cv_none), cv);
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.type.simple]/1:
 *
 *     simple-type-specifier:
 *         nested-name-specifier_opt type-name
 *
 * [basic.lookup.qual]/1: the type-name is looked up in the scope the
 * nested-name-specifier nominates: a member of a namespace
 * ([namespace.qual]) or of a class that is a type, a nested class or
 * enumeration or a member typedef-name ([class.nest]/1, [class.mem]/3).
 */
Analysed<QualifiedType>
SemanticAnalysis::qualified_type_name(SyntaxRef n, bool allow_placeholder)
{
    TypeIndex type{};
    Qualifiers cv = cv_none;
    DeclarationTail written(n, 0);
    if (n.size() != 2 || !written.first.is(SyntaxKind::NestedNameSpecifier) ||
        !written.second.is_identifier()) {
        /* [temp.names]: nested-name-specifier template_opt
           simple-template-id */
        if ((n.size() == 2 &&
             written.first.is(SyntaxKind::NestedNameSpecifier) &&
             written.second.is(SyntaxKind::SimpleTemplateId)) ||
            (n.size() == 3 &&
             written.first.is(SyntaxKind::NestedNameSpecifier) &&
             written.second.is(StandardKeyword::Template) &&
             written.third.is(SyntaxKind::SimpleTemplateId))) {
            const auto qualifier = nested_name_specifier(written.first);
            if (qualifier.result() != AnalysisResult::WellFormed)
                return qualifier.result();
            const NominatedScope &scope = qualifier.value();
            /* a namespace's member template or a class's (a member
               alias template, member_template_declaration) */
            if (!is_namespace(declared_or_none(scope.entity)) &&
                entity_table[scope.entity].kind != Entity::Kind::ClassType)
                return not_supported_because(
                    n, "temp.names",
                    "a template-id qualified by neither namespace nor class");
            const AnalysisResult made = template_type(
                last_element(n.elements()), scope.entity, true, type, cv);
            if (made != AnalysisResult::WellFormed)
                return made;
            return QualifiedType::make(type, cv);
        }
        return not_supported_because(
            n, "dcl.type.simple",
            "a qualified type specifier that is no name or template-id");
    }
    const auto qualifier = nested_name_specifier(written.first, true);
    if (qualifier.result() != AnalysisResult::WellFormed)
        return qualifier.result();
    const NominatedScope &scope = qualifier.value();
    TokenIndex t = written.second.token();
    if (scope.dependent) {
        /* [temp.res]/5: a qualified name in a context the parser assumes
           names a type (C++20's implicit typename), with a dependent
           nested-name-specifier: typename Q::name */
        return QualifiedType::make(
            dependent_member_type(scope.dependent, tokens.identifier(t)),
            cv_none);
    }
    LookupResult found = lookup_qualified(scope.entity, tokens.identifier(t),
                                          LookupFilter::Types);
    /* [class.member.lookup]/6 in a class */
    if (found.ambiguous && !is_namespace(declared_or_none(scope.entity)))
        return ambiguous_member_name(t);
    if (found.ambiguous)
        return ill_formed_at_token(t,
                                   "the use of a name is ill-formed if it "
                                   "does not allow a unique declaration to "
                                   "be chosen from those found in the "
                                   "namespaces",
                                   "namespace.qual");
    Optional<sema::Declared> e = found.entity;
    /* [basic.lookup.qual]/1: a qualified name that lookup in the nominated
       namespace or class does not find is ill-formed, unless a declaration
       analysis does not know may declare it */
    if (!e && !found.unknown && !found.unknown_entity &&
        !unparsed_may_declare_in(tokens.identifier(t), scope.entity)) {
        LookupResult any = lookup_qualified(scope.entity, tokens.identifier(t),
                                            LookupFilter::Any);
        if (!any.entity && !any.unknown && !any.unknown_entity &&
            !any.ambiguous)
            return ill_formed_at_token(t,
                                       "the name after the "
                                       "nested-name-specifier is not found "
                                       "in the namespace or class it "
                                       "nominates",
                                       "basic.lookup.qual");
    }
    /* [class.qual]/2: "in a lookup in which function names are not ignored
       and the nested-name-specifier nominates a class C: if the name
       specified after the nested-name-specifier, when looked up in C, is
       the injected-class-name of C ..., the name is instead considered to
       name the constructor of class C": no type, `A::A a;` is ill-formed. */
    if (!is_namespace(declared_or_none(scope.entity)) &&
        (!e || e->index() == scope.entity.index()) &&
        tokens.identifier(t) == entity_table[scope.entity].name &&
        entity_table[scope.entity].kind == Entity::Kind::ClassType &&
        !entity_table[scope.entity].instantiation)
        return ill_formed_at_token(t,
                                   "the injected-class-name of the nominated "
                                   "class after a nested-name-specifier "
                                   "names its constructor, not a type",
                                   "class.qual");
    /* [temp.names]/1: a qualified class template's name is no type
       without its template arguments (ns::B, clang's "use of class
       template 'ns::B' requires template arguments") */
    /* (not before ( or {: a functional cast's placeholder, [dcl.type.class.deduct]/2) */
    if (!e && !allow_placeholder && found.unknown_entity &&
        class_template_of(found.unknown_entity) &&
        !is_operator(tokens[t + 1], PreprocessingOpOrPunc::LeftParenthesis) &&
        !is_operator(tokens[t + 1], PreprocessingOpOrPunc::LeftBrace) &&
        type_argument_expected(t))
        return ill_formed_at_token(t,
                                   "a class template's name is no type "
                                   "without its template arguments",
                                   "temp.names");
    if (!e && allow_placeholder) {
        Optional<sema::Declared> cand = found.unknown_entity;
        if (!cand) {
            LookupResult any = lookup_qualified(
                scope.entity, tokens.identifier(t), LookupFilter::Any);
            if (!any.ambiguous) {
                cand = any.entity;
                if (!cand)
                    cand = any.unknown_entity;
            }
        }
        if (cand && class_template_for_deduction(cand))
            e = cand;
        /* an alias template whose arguments are all defaulted, written
           without them */
        if (!e && cand) {
            TypeIndex aliased{};
            AnalysisResult defaulted = AnalysisResult::WellFormed;
            if (alias_template_defaulted(n, cand.value(), aliased, defaulted)) {
                if (defaulted != AnalysisResult::WellFormed)
                    return defaulted;
                return QualifiedType::make(aliased, cv_none);
            }
        }
    }
    const AnalysisResult named =
        named_member_type(n, t, e, "basic.lookup.qual", type, cv,
                          allow_placeholder, declared_or_none(scope.entity));
    if (named != AnalysisResult::WellFormed)
        return named;
    return QualifiedType::make(type, cv);
}

/*
 * The entity e a qualified type-name found (t its identifier): a class,
 * enumeration or typedef-name, accessible ([class.access]/1), as a type and
 * its cv-qualifiers; anything else is not supported yet (cited by citation).
 */
AnalysisResult SemanticAnalysis::named_member_type(
    SyntaxRef n, TokenIndex t, Optional<sema::Declared> e_declared,
    const char *citation, TypeIndex &type, Qualifiers &cv,
    bool allow_placeholder, Optional<sema::Declared> naming_declared)
{
    Optional<sema::Declared> e = e_declared;
    Optional<sema::Declared> naming = naming_declared;
    /* [temp.res]/3, [dcl.type.simple]/2: the name of a
       typename-specifier or type-name names a type; a variable, function
       or enumerator found is ill-formed (in a substitution, a deduction
       failure: [temp.deduct]/11.3) */
    if (e && (entity_table[e].kind == Entity::Kind::Variable ||
              entity_table[e].kind == Entity::Kind::Function ||
              entity_table[e].kind == Entity::Kind::Enumerator))
        return ill_formed_at_token(t, "the qualified name does not name a type",
                                   citation);
    if (allow_placeholder && e && class_template_for_deduction(e)) {
        type = class_placeholder_type(e.value()).unqualified();
        return AnalysisResult::WellFormed;
    }
    if (!e || (entity_table[e].kind != Entity::Kind::ClassType &&
               entity_table[e].kind != Entity::Kind::Enumeration &&
               entity_table[e].kind != Entity::Kind::TypedefName)) {
        /* [temp.res]/5, [namespace.qual]: the nominated scope declares no
           such name */
        /* (in a class template's instantiation too, outside function
           bodies, substitutions and calls' overload resolution (CWG1391:
           a candidate may be eliminated before its class is needed), when
           the class named is complete: its
           members are all declared, typename T::type of a T that has
           none) */
        bool complete_class =
            naming &&
            entity_table[naming.value()].kind == Entity::Kind::ClassType &&
            entity_table[naming.value()].defined &&
            entity_table[naming.value()].details().size &&
            naming->index() != scope_of(defining_class).index() &&
            !class_defined_with_errors(class_of(naming.value())) &&
            !function_state.active && !substituting && !resolving_calls;
        if (!e && naming && (!instantiation_depth || complete_class) &&
            (!defining_class || complete_class) &&
            !n.is(SyntaxKind::TypeRequirement) &&
            !unparsed_may_declare_in(tokens.identifier(t),
                                     scope_at(naming.value()))) {
            LookupResult any =
                lookup_qualified(scope_at(naming.value()), tokens.identifier(t),
                                 LookupFilter::Any);
            if (!any.entity && !any.unknown && !any.ambiguous &&
                !any.unknown_entity)
                return ill_formed_at_token(
                    t, "the nominated scope has no type of this name",
                    citation);
        }
        return not_supported_because(
            n, citation, "a qualified name that finds no analysed type");
    }
    /* [namespace.udecl]/19: named in the class whose using-declaration
       introduced it, with that declaration's access */
    if (!entity_table[e].enclosing.is_global() &&
        entity_table[entity_table[e].enclosing].kind ==
            Entity::Kind::ClassType &&
        (!accessible(e.value(), class_or_none(index_of(naming))) ||
         !accessible_through(e.value(), class_or_none(index_of(naming))))) {
        const char *rule = "a private or protected member's name can be used "
                           "only by members and friends of the class in "
                           "which it is declared";
        /* (a substitution fails by it) */
        if (instantiation_depth || substituting) {
            VTRY(denied, access_error(t, rule, "class.access"));
        }
        /* [impl.clang] the type named all the same: the declaration is
           ill-formed and declares */
        static_cast<void>(recovered_error_at(t, rule, "class.access"));
    }
    /* [ext:gnu_attributes] a qualified typedef-name's aligned */
    if ((entity_table[e].kind == Entity::Kind::TypedefName &&
         entity_table[e].details().alignment) ||
        entity_table[e].details().self_typedef_alignment)
        return not_supported_because(
            n, "ext.gnu", "a qualified typedef-name with an aligned attribute");
    used(t, index_of(e));
    type = entity_table[e].type.unqualified();
    if (entity_table[e].kind == Entity::Kind::TypedefName)
        cv = entity_table[e].type.cv();
    return AnalysisResult::WellFormed;
}

/*
 * [class.access.base]/5: the type e that unqualified lookup found in the
 * scope of class N (found.naming_class), as a member of one of N's bases:
 * a member type of that base, or the base's injected-class-name
 * ([class.pre]/2), a public member of the base itself, is named in N.
 */
AnalysisResult
SemanticAnalysis::base_member_type_access(TokenIndex t, sema::Declared e,
                                          const LookupResult &found)
{
    sema::Scope naming = scope_at(index_of(found.naming_class));
    Optional<sema::Scope> declared = optional_scope(found.found_in);
    Access access = entity_table[e].access;
    bool ambiguous = false;
    if (entity_table[e].kind == Entity::Kind::ClassType &&
        (e.index() == naming.index() ||
         base_step(naming.as_class(), class_of(e), ambiguous))) {
        declared = optional_scope(e);
        access = Access::Public;
    }
    if (declared == naming ||
        entity_table[index_of(declared)].kind != Entity::Kind::ClassType ||
        accessible_named_in(naming.to_class(), declared->to_class(), access))
        return AnalysisResult::WellFormed;
    return access_error(t,
                        "a member of a base class named in a derived "
                        "class is accessible only where it is "
                        "accessible as a member of that class",
                        "class.access.base");
}

/*
 * A name the grammar requires to be a class's: a type-name, or
 * nested-name-specifier type-name, found by unqualified or qualified lookup
 * that considers types only ([basic.lookup.elab]/1's and [class.derived]/2's
 * "non-type names are ignored").  [dcl.typedef]/1: a typedef-name "is thus
 * a synonym for another type": one that names a class is the class.
 */
AnalysisResult SemanticAnalysis::named_class(SyntaxElement name, SyntaxRef at,
                                             Optional<sema::Declared> &c,
                                             TokenIndex &id)
{
    c = {};
    LookupResult found;
    if (name.is_token()) {
        if (tokens[name.token()].kind != TokenKind::Identifier)
            return not_supported_because(at, "basic.lookup.qual",
                                         "a base name that is no identifier");
        id = name.token();
        found = lookup_unqualified(tokens.identifier(id), LookupFilter::Types);
    } else {
        DeclarationTail qualified(name, 0);
        if (name.size() != 2 ||
            !qualified.first.is(SyntaxKind::NestedNameSpecifier) ||
            !qualified.second.is_identifier())
            /* a simple-template-id, a decltype-specifier */
            return not_supported_because(
                at, "basic.lookup.qual",
                "a base specifier that is no plain or qualified name");
        VTRY_VALUE(scope, nested_name_specifier(qualified.first));
        id = qualified.second.token();
        found = lookup_qualified(scope.entity, tokens.identifier(id),
                                 LookupFilter::Types);
        /* [class.derived]/2, [class.base.init]/2: a name a defined class
           declares as no type denotes no class */
        if (!found.entity && !found.unknown && !found.ambiguous &&
            !scope.entity.is_global() &&
            entity_table[scope.entity].kind == Entity::Kind::ClassType &&
            entity_table[scope.entity].defined &&
            !entity_table[scope.entity].held_by_template) {
            LookupResult any = lookup_qualified(
                scope.entity, tokens.identifier(id), LookupFilter::Any);
            if (any.entity && !any.unknown && !any.ambiguous &&
                (entity_table[any.entity].kind == Entity::Kind::Variable ||
                 entity_table[any.entity].kind == Entity::Kind::Function))
                return ill_formed_at_token(id,
                                           "a class-or-decltype shall "
                                           "denote a class type",
                                           "class.derived");
        }
    }
    if (found.ambiguous)
        return ill_formed_at_token(id,
                                   "a name found in two different namespaces "
                                   "whose declarations do not declare the "
                                   "same entity is ill-formed",
                                   "namespace.udir");
    if (!found.entity)
        return not_supported_because(at, "basic.lookup.qual",
                                     "a base class name that is not found");
    sema::Declared e = found.entity.value();
    sema::Declared named = e;
    if (entity_table[e].kind == Entity::Kind::TypedefName) {
        const struct Type &t = type_table[entity_table[e].type.unqualified()];
        /* [class.derived]/2: "A class-or-decltype shall denote a
           (possibly cv-qualified) class type" */
        switch (t.kind) {
        case Type::Kind::Fundamental:
        case Type::Kind::Array:
        case Type::Kind::Function:
        case Type::Kind::Pointer:
        case Type::Kind::LvalueReference:
        case Type::Kind::RvalueReference:
        case Type::Kind::Enumeration:
        case Type::Kind::PointerToMember:
            return ill_formed_at_token(id,
                                       "a class-or-decltype shall denote a "
                                       "class type",
                                       "class.derived");
        default:
            break;
        }
        if (t.kind != Type::Kind::ClassType)
            return not_supported_because(
                at, "basic.lookup.qual",
                "a base typedef-name of a non-class type");
        named = declared_of(t.entity);
    }
    if (entity_table[named].kind != Entity::Kind::ClassType)
        return not_supported_because(at, "basic.lookup.qual",
                                     "a base name that is no analysed class");
    VTRY(allowed, member_access_allowed(id, declared_of(e)));
    used(id, e);
    c = declared_or_none(named);
    return AnalysisResult::WellFormed;
}

/*
 * Whether the name at t, when it is a whole template-argument, is one of a
 * known class or alias template's type parameters (else, a template
 * template parameter's or a builtin template's, it may name a template:
 * [temp.arg.template]/1).  A name that is no whole template-argument is a
 * type where it stands.
 */
bool SemanticAnalysis::type_argument_expected(TokenIndex t) const
{
    if (!t)
        return true;
    auto op = [&](TokenIndex k) {
        if (tokens[k].kind != TokenKind::OperatorOrPunctuator)
            return PreprocessingOpOrPunc::Semicolon;
        return preprocessing_op_or_punc_primary(tokens[k].op_or_punc);
    };
    PreprocessingOpOrPunc before = op(t - 1), after = op(t + 1);
    if ((before != PreprocessingOpOrPunc::Less &&
         before != PreprocessingOpOrPunc::Comma) ||
        (after != PreprocessingOpOrPunc::Greater &&
         after != PreprocessingOpOrPunc::GreaterGreater &&
         after != PreprocessingOpOrPunc::Comma))
        return true;
    /* the template-argument-list's < and this argument's position */
    uint32_t index = 0;
    int depth = 0;
    TokenIndex k = t;
    TokenIndex second{1u};
    while (second < k) {
        k--;
        PreprocessingOpOrPunc o = op(k);
        if (o == PreprocessingOpOrPunc::Greater ||
            o == PreprocessingOpOrPunc::RightParenthesis ||
            o == PreprocessingOpOrPunc::RightBracket)
            depth++;
        else if (o == PreprocessingOpOrPunc::GreaterGreater)
            depth += 2;
        else if (o == PreprocessingOpOrPunc::LeftParenthesis ||
                 o == PreprocessingOpOrPunc::LeftBracket)
            depth--;
        else if (o == PreprocessingOpOrPunc::Less && depth-- == 0)
            break;
        else if (o == PreprocessingOpOrPunc::Comma && depth == 0)
            index++;
        if (depth < 0 || o == PreprocessingOpOrPunc::Semicolon ||
            o == PreprocessingOpOrPunc::LeftBrace)
            return false;
    }
    if (!k || op(k) != PreprocessingOpOrPunc::Less ||
        tokens[k - 1].kind != TokenKind::Identifier)
        return false;
    LookupResult found =
        lookup_unqualified(tokens.identifier(k - 1), LookupFilter::Any);
    Optional<sema::Declared> e = found.entity;
    if (!e)
        e = found.unknown_entity;
    TemplateRef r = class_template_of(e);
    if (!r)
        r = alias_template_of(e);
    if (!r || !function_templates[r].parameter_count)
        return false;
    const FunctionTemplate &f = function_templates[r];
    uint32_t last = f.parameter_count - 1;
    if (index > last) {
        if (!template_parameter_is_pack(f.first_parameter + last))
            return false;
        index = last;
    }
    TemplateParameterParts form;
    if (!template_parameter_form(
            template_parameter_nodes[f.first_parameter + index], form))
        return false;
    return form.type && !form.template_template;
}

} // namespace cplusplus
