/*
 * namespace-definition.cpp: [namespace.def] Namespace definition.
 *
 *     namespace-definition:
 *             named-namespace-definition
 *             unnamed-namespace-definition
 *             nested-namespace-definition
 *
 *     named-namespace-definition:
 *             inline_opt namespace attribute-specifier-seq_opt identifier { namespace-body }
 *
 *     unnamed-namespace-definition:
 *             inline_opt namespace attribute-specifier-seq_opt { namespace-body }
 *
 *     nested-namespace-definition:
 *             namespace enclosing-namespace-specifier :: inline_opt identifier { namespace-body }
 *
 *     enclosing-namespace-specifier:
 *             identifier
 *             enclosing-namespace-specifier :: inline_opt identifier
 *
 *     namespace-body:
 *             declaration-seq_opt
 *
 * namespace-body passes its declaration-seq through.
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{

NodeIndex Parser::namespace_definition()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool inline_ = accept(StandardKeyword::Inline);
    add_token(); /* namespace */
    TokenIndex attributes_at = position;
    NodeIndex attributes = attribute_specifier_seq();
    if (failed())
        return 0;
    if (at(StandardKeyword::Extension))
        return beyond_this_step();
    SyntaxKind kind = SyntaxKind::UnnamedNamespaceDefinition;
    unsigned entered = 0;
    if (at_identifier() && at(PreprocessingOpOrPunc::ColonColon, 1)) {
        if (attributes)
            return violates("no attribute-specifier-seq in a "
                            "nested-namespace-definition",
                            "namespace.def", attributes_at);
        /* [namespace.def]/3 (C++20's nested-namespace-definition):
           namespace A::B::C { } is namespace A { namespace B { namespace
           C { } } }; "inline" may precede each but the first */
        if (inline_)
            return expected("no 'inline' before a nested-namespace-definition",
                            "namespace.def");
        kind = SyntaxKind::NestedNamespaceDefinition;
        size_t enclosing_mark = begin_node();
        TokenIndex enclosing_first = position;
        unsigned names_in_specifier = 0;
        for (;;) {
            bool inline_part = false;
            if (names_in_specifier && at(StandardKeyword::Inline)) {
                add_token();
                inline_part = true;
            }
            if (!at_identifier())
                return expected("an identifier", "namespace.def");
            names.enter_namespace(tokens.identifier(position), inline_part);
            entered++;
            add_token();
            names_in_specifier++;
            if (!at(PreprocessingOpOrPunc::ColonColon))
                break;
            if (!at_identifier(1) && !at(StandardKeyword::Inline, 1))
                return expected("an identifier after '::'", "namespace.def");
            /* the last identifier is the nested-namespace-definition's:
               the specifier is what comes before its '::' */
            bool last =
                at_identifier(1) && !at(PreprocessingOpOrPunc::ColonColon, 2);
            if (at(StandardKeyword::Inline, 1))
                last = at_identifier(2) &&
                       !at(PreprocessingOpOrPunc::ColonColon, 3);
            if (last) {
                if (names_in_specifier > 1)
                    finish_node(SyntaxKind::EnclosingNamespaceSpecifier,
                                enclosing_mark, enclosing_first);
                add_token(); /* :: */
                bool inline_last = accept(StandardKeyword::Inline);
                names.enter_namespace(tokens.identifier(position), inline_last);
                entered++;
                add_token();
                break;
            }
            add_token(); /* :: */
        }
    } else if (at_identifier()) {
        kind = SyntaxKind::NamedNamespaceDefinition;
        names.enter_namespace(tokens.identifier(position), inline_);
        entered++;
        add_token();
    } else {
        names.enter_namespace(0, inline_);
        entered++;
    }
    /* [namespace.def]: an attribute-specifier-seq is before the name */
    if (at(PreprocessingOpOrPunc::LeftBracket) &&
        attribute_specifier_seq_end(0)) {
        diagnostics.issue(DiagnosticId::ParseMisplacedAttributes,
                          tokens.location(position));
        attribute_specifier_seq();
        if (failed())
            return 0;
    }
    /* [ext.gnu] GCC's attributes of a namespace follow its name
       (namespace std __attribute__ ((__visibility__ ("default"))) { ...) */
    if (kind == SyntaxKind::NestedNamespaceDefinition && at_gnu_attribute())
        return violates("no attributes on a nested-namespace-definition",
                        "ext.gnu", position);
    gnu_attributes_opt();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::LeftBrace))
        return expected("'{' to begin the namespace-body", "namespace.def");
    enclosing_braces++;
    declaration_seq(true);
    enclosing_braces--;
    for (unsigned i = 0; i < entered; i++)
        names.leave();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightBrace))
        return expected("'}' to end the namespace-body", "namespace.def");
    return finish_node(kind, mark, first);
}

/* the lookups of a using-directive or a namespace-alias-definition */
class NamespacesOnly
{
  public:
    explicit NamespacesOnly(DeclaredNames &names) : names(names)
    {
        names.namespaces_only = true;
    }
    ~NamespacesOnly()
    {
        names.namespaces_only = false;
    }
    NamespacesOnly(const NamespacesOnly &) = delete;
    NamespacesOnly &operator=(const NamespacesOnly &) = delete;

  private:
    DeclaredNames &names;
};

/*
 * [namespace.alias]:
 *
 *     namespace-alias-definition:
 *             namespace identifier = qualified-namespace-specifier ;
 *
 *     qualified-namespace-specifier:
 *         nested-name-specifier_opt namespace-name
 *
 * [namespace.alias]/2: "The identifier in a namespace-alias-definition
 * becomes a namespace-alias and denotes the namespace denoted by the
 * qualified-namespace-specifier."
 */
NodeIndex Parser::namespace_alias_definition()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* namespace */
    uint32_t alias = tokens.identifier(position);
    add_token();
    add_token(); /* = */
    size_t specifier_mark = begin_node();
    TokenIndex specifier_first = position;
    ScopeIndex scope = 0;
    bool known = false;
    NamespacesOnly lookup(names);
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!at_identifier())
        return expected("a namespace-name", "namespace.alias");
    ScopeIndex nominated = 0;
    NameKind kind{};
    if (qualifier)
        kind = names.lookup_qualified(scope, tokens.identifier(position),
                                      nominated);
    else
        kind = names.lookup_unqualified(tokens.identifier(position), nominated);
    if (kind != NameKind::NamespaceName && tokens.files.behavior.sema2)
        return expected("a namespace-name", "namespace.alias");
    if (kind != NameKind::NamespaceName)
        /* [namespace.alias]/1: a namespace-name is required; a name the
           parser does not know may be a later step's */
        return beyond_this_step();
    add_token();
    if (qualifier)
        finish_node(SyntaxKind::QualifiedNamespaceSpecifier, specifier_mark,
                    specifier_first);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the namespace-alias-definition",
                        "namespace.alias");
    names.declare_namespace_alias(alias, nominated);
    return finish_node(SyntaxKind::NamespaceAliasDefinition, mark, first);
}

/*
 * [namespace.udir]:
 *
 *     using-directive:
 *         attribute-specifier-seq_opt using namespace nested-name-specifier_opt namespace-name ;
 *
 * [namespace.udir]/2: "A using-directive specifies that the names in the
 * nominated namespace can be used in the scope in which the using-directive
 * appears after the using-directive."
 */
NodeIndex Parser::using_directive()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    add_token(); /* using */
    add_token(); /* namespace */
    ScopeIndex scope = 0;
    bool known = false;
    NamespacesOnly lookup(names);
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!at_identifier())
        return expected("a namespace-name", "namespace.udir");
    ScopeIndex nominated = 0;
    NameKind kind{};
    /* [namespace.udir]/1: "During the lookup for a namespace-name or for a
       name in a nested-name-specifier in a using-directive, only namespace
       names are considered" (index, a namespace beside <strings.h>'s
       function index) */
    if (qualifier)
        kind = names.lookup_qualified_nested(scope, tokens.identifier(position),
                                             nominated);
    else
        kind = names.lookup_unqualified_nested(tokens.identifier(position),
                                               nominated);
    if (kind != NameKind::NamespaceName && tokens.files.behavior.sema2)
        return expected("a namespace-name", "namespace.udir");
    if (kind != NameKind::NamespaceName)
        return beyond_this_step();
    add_token();
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the using-directive", "namespace.udir");
    names.use_namespace(nominated);
    return finish_node(SyntaxKind::UsingDirective, mark, first);
}

/*
 * [dcl.link]:
 *
 *     linkage-specification:
 *         extern string-literal { declaration-seq_opt }
 *         extern string-literal declaration
 *
 * [dcl.link]/2: "The string-literal indicates the required language
 * linkage"; which ones are supported is implementation-defined, a semantic
 * matter.
 */
NodeIndex Parser::linkage_specification()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    /* [ext.gnu]: GNU attributes (e.g. __attribute__((visibility("default"))))
       may precede extern "C" in a linkage-specification. */
    if (at_attribute_specifier()) {
        attribute_specifier_seq();
        if (failed())
            return 0;
    }
    add_token(); /* extern */
    add_token(); /* string-literal */
    if (accept(PreprocessingOpOrPunc::LeftBrace)) {
        enclosing_braces++;
        declaration_seq(true);
        enclosing_braces--;
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightBrace))
            return expected("'}' to end the linkage-specification", "dcl.link");
    } else {
        declaration();
        if (failed())
            return 0;
    }
    return finish_node(SyntaxKind::LinkageSpecification, mark, first);
}

} // namespace cplusplus
