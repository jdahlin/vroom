/*
 * enum-specifier.cpp: [dcl.enum] Enumeration declarations.
 *
 *     enum-name:
 *         identifier
 *
 *     enum-key:
 *         enum
 *         enum class
 *         enum struct
 *
 * [dcl.enum]/2: "The enumeration type declared with an enum-key of only
 * enum is an unscoped enumeration, and its enumerators are unscoped
 * enumerators."  An unscoped enumerator is declared in the scope the
 * enumeration is in ([basic.scope.enum]); a scoped one in the
 * enumeration's own, which declared_names does not keep.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{
namespace
{

/* enum-key: one token passes through; *scoped when it is enum class or
   enum struct */
void enum_key(Parser &p, bool *scoped)
{
    size_t mark = p.begin_node();
    TokenIndex first = p.position;
    p.add_token(); /* enum */
    *scoped =
        p.accept(StandardKeyword::Class) || p.accept(StandardKeyword::Struct);
    if (*scoped)
        p.finish_node(SyntaxKind::EnumKey, mark, first);
}

/* what a nested-name-specifier in an enum-head-name says is defined: the
   member `name` of the class or namespace `of` (name 0: not known) */
struct EnumMember {
    ScopeIndex of;
    uint32_t name = 0;
};

/*
 *     enum-head-name:
 *         nested-name-specifier_opt identifier
 *
 * An identifier alone passes through.  *name is the identifier when there
 * is no nested-name-specifier.  Nothing when there is no identifier.
 */
NodeIndex enum_head_name(Parser &p, uint32_t *name, bool *qualified,
                         EnumMember &member)
{
    size_t mark = p.begin_node();
    TokenIndex first = p.position;
    *name = 0;
    *qualified = false;
    ScopeIndex scope = 0;
    bool known = false;
    NodeIndex qualifier;
    if (p.nested_name_specifier_follows(0)) {
        qualifier = p.nested_name_specifier(&scope, &known);
        if (p.failed())
            return {};
    }
    if (!p.at_identifier()) {
        if (qualifier)
            return p.expected("an identifier after the nested-name-specifier",
                              "dcl.enum");
        return {};
    }
    uint32_t identifier = p.tokens.identifier(p.position);
    p.add_token();
    /* enum-head-name: nested-name-specifier_opt identifier: no
       simple-template-id names an enumeration */
    if (p.at(PreprocessingOpOrPunc::Less))
        return p.expected("no template-argument-list after an enum-name",
                          "dcl.enum");
    if (!qualifier) {
        *name = identifier;
        return {};
    }
    *qualified = true;
    if (known)
        member = {.of = scope, .name = identifier};
    return p.finish_node(SyntaxKind::EnumHeadName, mark, first);
}

/*
 *     enum-base:
 *         : type-specifier-seq
 */
NodeIndex enum_base(Parser &p)
{
    size_t mark = p.begin_node();
    TokenIndex first = p.position;
    p.add_token();
    DeclSpecifierFacts base;
    base.type_specifier_seq = true;
    base.enum_base = true;
    /* (no context of [temp.res]/5's: the analysis asks for typename) */
    base.implicit_typename = true;
    p.decl_specifier_seq(base, true);
    if (p.failed())
        return {};
    if (!base.node &&
        (p.at_identifier() || p.at(PreprocessingOpOrPunc::ColonColon)))
        /* a name the parser cannot classify (declared in a class, a
           template, or by a declaration kept as tokens) */
        return p.beyond_this_step();
    if (!base.node)
        return p.expected("a type-specifier-seq after ':'", "dcl.enum");
    return p.finish_node(SyntaxKind::EnumBase, mark, first);
}
} // namespace

/*
 *     opaque-enum-declaration:
 *         enum-key attribute-specifier-seq_opt enum-head-name enum-base_opt ;
 *
 * What follows the enum-key decides it before parsing: an enum-head-name
 * then ';', or an enum-base that ends with ';' (a type-specifier-seq has no
 * braces).  Otherwise the enum begins a decl-specifier-seq.
 */
bool Parser::opaque_enum_declaration_follows()
{
    unsigned i = 1;
    if (at(StandardKeyword::Class, i) || at(StandardKeyword::Struct, i))
        i++;
    i = attribute_specifier_seq_end(i);
    if (at(PreprocessingOpOrPunc::ColonColon, i))
        i++;
    while (at_identifier(i)) {
        if (at(PreprocessingOpOrPunc::ColonColon, i + 1)) {
            i += 2;
            continue;
        }
        /* [temp.expl.spec]/1.7: an explicit specialization's head names a
           member enumeration of a specialization, template<> enum class
           A<int>::E; */
        if (!explicit_declaration || !at(PreprocessingOpOrPunc::Less, i + 1))
            break;
        unsigned end = angle_group_end(i + 1);
        if (!end || !at(PreprocessingOpOrPunc::ColonColon, end))
            return false;
        i = end + 1;
    }
    if (!at_identifier(i))
        return false;
    i++;
    if (at(PreprocessingOpOrPunc::Semicolon, i))
        return true;
    if (!at(PreprocessingOpOrPunc::Colon, i))
        return false;
    unsigned depth = 0;
    for (i++;; i++) {
        const Token &t = peek(i);
        if (t.kind == TokenKind::EndOfFile)
            return false;
        if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis) ||
            is_operator(t, PreprocessingOpOrPunc::LeftBracket))
            depth++;
        else if ((is_operator(t, PreprocessingOpOrPunc::RightParenthesis) ||
                  is_operator(t, PreprocessingOpOrPunc::RightBracket)) &&
                 depth)
            depth--;
        else if (!depth && is_operator(t, PreprocessingOpOrPunc::LeftBrace))
            return false;
        else if (!depth && is_operator(t, PreprocessingOpOrPunc::Semicolon))
            return true;
    }
}

/*
 * [dcl.enum]/1: "If the enum-head-name of an opaque-enum-declaration
 * contains a nested-name-specifier, the declaration shall be an explicit
 * specialization" (a template-declaration's, P7's).  [dcl.enum]/2: "An
 * opaque-enum-declaration declaring an unscoped enumeration shall not omit
 * the enum-base."
 */
NodeIndex Parser::opaque_enum_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool scoped = false;
    enum_key(*this, &scoped);
    attribute_specifier_seq();
    if (failed())
        return {};
    TokenIndex name_first = position;
    uint32_t name = 0;
    bool qualified = false;
    EnumMember member;
    enum_head_name(*this, &name, &qualified, member);
    if (failed())
        return {};
    if (qualified && !explicit_declaration)
        return violates("an opaque-enum-declaration with a "
                        "nested-name-specifier only as an explicit "
                        "specialization",
                        "dcl.enum", name_first);
    bool base = false;
    if (at(PreprocessingOpOrPunc::Colon)) {
        enum_base(*this);
        if (failed())
            return {};
        base = true;
    }
    /* [ext.gnu] enum E; after E's declaration in this scope: GCC's and
       clang's redeclaration of the enumeration (-Wgnu-redeclared-enum) */
    bool redeclared = !scoped && !base && name && !qualified &&
                      names.declares_here(name) &&
                      at(PreprocessingOpOrPunc::Semicolon);
    if (!scoped && !base && !redeclared)
        return violates("an enum-base in the opaque-enum-declaration of an "
                        "unscoped enumeration",
                        "dcl.enum", position);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the opaque-enum-declaration", "dcl.enum");
    /* [dcl.enum]/3: a redeclaration; the definition's enumerators stay */
    if (name && !names.declares_here(name)) {
        /* (its region, empty until an enum-specifier defines it: an alias
           made before that finds the enumerators; [temp.dep.type]: a class
           template's is dependent, its enumerators not known yet) */
        ScopeIndex region = names.enter(ScopeKind::Enumeration);
        names.leave();
        names.declare(name, NameKind::TypeName, region,
                      names.within_class_template_member());
    }
    return finish_node(SyntaxKind::OpaqueEnumDeclaration, mark, first);
}

/*
 *     enum-specifier:
 *         enum-head { enumerator-list_opt }
 *         enum-head { enumerator-list , }
 *
 *     enum-head:
 *         enum-key attribute-specifier-seq_opt enum-head-name_opt enum-base_opt
 *
 * and [dcl.type.elab]'s
 *
 *     elaborated-enum-specifier:
 *         enum nested-name-specifier_opt identifier
 *
 * which is what an enum in a decl-specifier-seq is without the '{' (an
 * opaque-enum-declaration is a declaration of its own).  [dcl.type]/1: a
 * type-id's type-specifier-seq has no enum-specifier.  [dcl.enum]/2: "The
 * optional enum-head-name shall not be omitted in the declaration of a
 * scoped enumeration."  [basic.scope.pdecl]/3: the enum-name is declared
 * "immediately after the identifier ... in its enum-head".
 *
 * [ext:clang_later_edition_features] CWG2363, an error of the analysis:
 *
 *     elaborated-enum-specifier:
 *         enum-key nested-name-specifier_opt identifier
 */
NodeIndex Parser::enum_specifier_or_elaborated(DeclSpecifierFacts &facts)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool scoped = false;
    enum_key(*this, &scoped);
    NodeIndex attributes = attribute_specifier_seq();
    if (failed())
        return {};
    uint32_t name = 0;
    bool qualified = false;
    EnumMember member;
    TokenIndex name_first = position;
    enum_head_name(*this, &name, &qualified, member);
    if (failed())
        return {};
    bool has_name = position > name_first;
    bool base = false;
    if (at(PreprocessingOpOrPunc::Colon)) {
        enum_base(*this);
        if (failed())
            return {};
        base = true;
    }
    /* [class.friend]/2 [impl.clang] as clang reads it: no type is defined in a
       friend declaration */
    if (facts.friend_ && at(PreprocessingOpOrPunc::LeftBrace) &&
        !facts.type_specifier_seq)
        return violates("no enumeration defined in a friend declaration",
                        "class.friend", facts.friend_at);
    facts.declares_type = true;
    if (!at(PreprocessingOpOrPunc::LeftBrace) ||
        (facts.type_specifier_seq && !facts.definitions_parsed)) {
        if ((scoped && !has_name) || attributes || base)
            return expected("'{' to begin the enum-specifier's "
                            "enumerator-list",
                            "dcl.enum");
        if (!has_name)
            return expected("an identifier or '{' after 'enum'",
                            "dcl.type.elab");
        /* [dcl.type.elab]/3: "the enum keyword shall be used to refer to
           an enumeration"; a name not declared yet is the semantic
           analysis's error, and declared here so that the rest of the
           declaration parses */
        if (name && names.lookup_elaborated(name) != NameKind::TypeName)
            names.declare(name, NameKind::TypeName);
        facts.elaborated = true;
        facts.elaborated_at = first;
        return finish_node(SyntaxKind::ElaboratedEnumSpecifier, mark, first);
    }
    if (scoped && !has_name)
        return violates("an enum-head-name in the declaration of a scoped "
                        "enumeration",
                        "dcl.enum", position);
    if (pending.size() - mark > 1)
        finish_node(SyntaxKind::EnumHead, mark, first);
    /* [basic.scope.enum]/1: the enumerators' region */
    ScopeIndex region = names.enter(ScopeKind::Enumeration);
    names.leave();
    if (name) {
        names.define_type(names.declaring_scope(), name, region);
        names.declare(name, NameKind::TypeName, region);
    } else if (member.name) {
        names.define_type(member.of, member.name, region);
    }
    add_token(); /* { */
    enumerator_list(scoped, region);
    if (failed())
        return {};
    if (!accept(PreprocessingOpOrPunc::RightBrace))
        return expected("'}' to end the enumerator-list", "dcl.enum");
    /* [dcl.typedef]/2: a typedef-name declared with the enumeration names
       its enumerators too, as a class's (class_specifier) */
    facts.type_region = region;
    return finish_node(SyntaxKind::EnumSpecifier, mark, first);
}

void Parser::skip_to_enumerator_end()
{
    while (!at_end() && !at(PreprocessingOpOrPunc::Comma) &&
           !at(PreprocessingOpOrPunc::RightBrace)) {
        unsigned group = group_end(0);
        if (!group)
            group = 1;
        for (; group; group--)
            consume();
    }
}

/*
 *     enumerator-list:
 *         enumerator-definition
 *         enumerator-list , enumerator-definition
 *
 *     enumerator-definition:
 *         enumerator
 *         enumerator = constant-expression
 *
 *     enumerator:
 *         identifier attribute-specifier-seq_opt
 *
 * A ',' before the '}' is the enum-specifier's.  [basic.scope.pdecl]/4: "The point of
 * declaration for an enumerator is immediately after its
 * enumerator-definition."
 */
NodeIndex Parser::enumerator_list(bool scoped, ScopeIndex region)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    while (!at(PreprocessingOpOrPunc::RightBrace)) {
        size_t definition_mark = begin_node();
        TokenIndex definition_first = position;
        if (!at_identifier())
            return expected("an enumerator", "dcl.enum");
        uint32_t name = tokens.identifier(position);
        add_token();
        if (at_attribute_specifier()) {
            attribute_specifier_seq();
            if (failed())
                return {};
            finish_node(SyntaxKind::Enumerator, definition_mark,
                        definition_first);
        }
        if (accept(PreprocessingOpOrPunc::Equal)) {
            constant_expression();
            if (failed())
                return {};
            finish_node(SyntaxKind::EnumeratorDefinition, definition_mark,
                        definition_first);
        }
        names.declare_in(region, name, NameKind::Other);
        if (!scoped)
            names.declare(name, NameKind::Other);
        count++;
        /* (a recovery point: the enumerators after it are read all the same) */
        if (!at(PreprocessingOpOrPunc::Comma) &&
            !at(PreprocessingOpOrPunc::RightBrace)) {
            violation("expected '}' or ',' after an enumerator-definition",
                      "dcl.enum", position);
            skip_to_enumerator_end();
        }
        if (at(PreprocessingOpOrPunc::Comma) &&
            at(PreprocessingOpOrPunc::RightBrace, 1))
            break;
        if (!at(PreprocessingOpOrPunc::Comma))
            break;
        add_token();
    }
    NodeIndex list = 0;
    if (count > 1)
        list = finish_node(SyntaxKind::EnumeratorList, mark, first);
    accept(PreprocessingOpOrPunc::Comma);
    return list;
}

/*
 * [enum.udecl]:
 *
 *     using-enum-declaration:
 *         using elaborated-enum-specifier ;
 *
 * [enum.udecl]/2: it "introduces the enumerator names of the named
 * enumeration as if by a using-declaration for each enumerator": they are
 * not types, and declared_names does not keep an enumeration's
 * enumerators, so nothing is declared.
 *
 * [ext:clang_later_edition_features] CWG2621 (clang 23 takes it in C++20):
 *
 *     elaborated-enum-specifier:
 *         enum nested-name-specifier_opt simple-template-id
 *
 * an alias template's specialization that names an enumeration.
 */
NodeIndex Parser::using_enum_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* using */
    size_t specifier_mark = begin_node();
    TokenIndex specifier_first = position;
    add_token(); /* enum */
    if (at(StandardKeyword::Class) || at(StandardKeyword::Struct))
        return expected("a nested-name-specifier or identifier after 'enum' "
                        "(an elaborated-enum-specifier has no 'class')",
                        "dcl.type.elab");
    ScopeIndex scope = 0;
    bool known = false;
    const NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return {};
    if (!at_identifier())
        return expected("an enum-name", "dcl.type.elab");
    const uint32_t name = tokens.identifier(position);
    const size_t name_mark = begin_node();
    const TokenIndex name_first = position;
    NameKind kind = NameKind::NotDeclared;
    ScopeIndex region = 0;
    bool dependent = qualifier && qualifier_dependent;
    if (!qualifier)
        kind = names.lookup_unqualified(name, region, dependent);
    else if (known)
        kind =
            lookup_qualified_or_specialization(scope, name, region, dependent);
    add_token();
    if (at(PreprocessingOpOrPunc::Less)) {
        /* [ext:clang_later_edition_features] a simple-template-id of an
           alias template (see above); a name the parser cannot look up is a
           later step's */
        if (!is_template_kind(kind))
            return beyond_this_step();
        template_id_rest(name_mark, name_first, SyntaxKind::SimpleTemplateId);
        if (failed())
            return {};
    }
    finish_node(SyntaxKind::ElaboratedEnumSpecifier, specifier_mark,
                specifier_first);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the using-enum-declaration", "enum.udecl");
    /* [enum.udecl]/2: "A using-enum-declaration introduces the enumerator
       names of the named enumeration as if by a using-declaration for each
       enumerator." */
    if (region && names.kind_of(region) == ScopeKind::Enumeration)
        names.use_namespace(region);
    return finish_node(SyntaxKind::UsingEnumDeclaration, mark, first);
}

} // namespace cplusplus

} // extern "C++"
