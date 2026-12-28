/*
 * using-declaration.cpp: [namespace.udecl] The using declaration.
 *
 *     using-declaration:
 *         using using-declarator-list ;
 *
 *     using-declarator-list:
 *         using-declarator ..._opt
 *         using-declarator-list , using-declarator ..._opt
 *
 * [ext:clang_using_declarator_attributes] clang accepts attributes after
 * a using-declarator.
 *
 * [namespace.udecl]/1: "the unqualified-id is declared in the declarative
 * region in which the using-declaration appears as a synonym for each
 * declaration introduced by the using-declarator": the name gets the kind
 * the qualified lookup finds.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* [ext:clang_using_declarator_attributes]: an attribute-specifier-seq, the
   tokens up to `using`, before a using-declaration; an alias-declaration
   has its own after the identifier ([dcl.pre]/1) */
NodeIndex Parser::attributed_using_declaration(unsigned using_)
{
    if (at(StandardKeyword::Enum, using_ + 1) ||
        (at_identifier(using_ + 1) &&
         (at(PreprocessingOpOrPunc::Equal, using_ + 2) ||
          at_attribute_specifier(using_ + 2))))
        return violates_whatever_the_names(
            "an attribute-specifier-seq after an alias-declaration's "
            "identifier",
            "dcl.pre", position);
    return using_declaration();
}

NodeIndex Parser::using_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at_attribute_specifier() || at_gnu_attribute())
        attribute_specifier_seq();
    if (failed())
        return 0;
    add_token(); /* using */
    if (!comma_list(
            SyntaxKind::UsingDeclaratorList, [this] { using_declarator(); },
            [this] {
                /* GNU attributes after a using-declarator (clang's
                   extension; libc++'s using_if_exists) */
                if (at_gnu_attribute())
                    gnu_attributes_opt();
                /* [ext:clang_using_declarator_attributes] and the
                   standard's attribute-specifiers there (abseil's
                   [[clang::annotate]]) */
                if (!failed() && at_attribute_specifier())
                    attribute_specifier_seq();
            }))
        return 0;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the using-declaration", "namespace.udecl");
    return finish_node(SyntaxKind::UsingDeclaration, mark, first);
}

/*
 *     using-declarator:
 *         typename_opt nested-name-specifier unqualified-id
 *
 * The unqualified-ids that are operator names are operator-function.cpp's.
 * A using-declarator with typename names a type ([temp.res]/5); one that
 * names a constructor declares no name; a name
 * the parser cannot look up (a class's member) is declared as nothing.
 */
NodeIndex Parser::using_declarator()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool typename_ = accept(StandardKeyword::Typename);
    ScopeIndex scope = 0;
    bool known = false;
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!qualifier)
        return expected("a nested-name-specifier", "namespace.udecl");
    /* the unqualified-id's own template-id would overwrite it */
    uint32_t qualifier_name = last_qualifier_name;
    /* unqualified-id: no template keyword before it */
    if (at(StandardKeyword::Template))
        return expected("an unqualified-id after the nested-name-specifier",
                        "namespace.udecl");
    uint32_t name = 0;
    if (at(StandardKeyword::Operator)) {
        operator_unqualified_id();
        if (failed())
            return 0;
    } else if (at(PreprocessingOpOrPunc::Tilde)) {
        size_t tilde_mark = begin_node();
        TokenIndex tilde_first = position;
        add_token();
        if (at(StandardKeyword::Decltype))
            return beyond_this_step();
        if (!at_identifier())
            return expected("a type-name after '~'", "expr.prim.id.unqual");
        add_token();
        finish_node(SyntaxKind::UnqualifiedId, tilde_mark, tilde_first);
    } else if (at_identifier()) {
        name = tokens.identifier(position);
        add_token();
    } else {
        return expected("an unqualified-id", "namespace.udecl");
    }
    /* [namespace.udecl]/5: "A using-declarator shall not name a
       template-id." */
    if (at(PreprocessingOpOrPunc::Less))
        return violates_whatever_the_names(
            "no template-id in a using-declarator", "namespace.udecl",
            position);
    /* [class.qual]/2: in a member-declaration, a name that is "the same as
       the identifier or the simple-template-id's template-name in the last
       component of the nested-name-specifier" names the constructor, and
       [namespace.udecl]/1: only a using-declarator that "does not name a
       constructor" declares its unqualified-id.  A template parameter, an
       alias or a class of that name keeps its meaning. */
    bool constructor = name && name == qualifier_name &&
                       names.kind_of(names.current()) == ScopeKind::Class;
    if (name && !constructor) {
        NameKind kind = NameKind::NotDeclared;
        ScopeIndex owned = 0;
        bool dependent = false;
        if (typename_) {
            kind = NameKind::TypeName;
            /* [temp.dep.type]/9: a type named through a dependent
               nested-name-specifier is dependent */
            dependent = qualifier_dependent;
        } else if (known) {
            dependent = qualifier_dependent;
            kind = names.lookup_qualified(scope, name, owned, dependent);
        } else if (qualifier_dependent) {
            /* [temp.dep.type]/6, [temp.res]/4: what a dependent base's
               member is, the parser cannot tell, but it names no type
               without typename: it is declared as something that is no
               type, as a call of it in a member's body needs */
            kind = NameKind::Other;
            dependent = true;
            /* a member template the class's bases declare (the qualifier
               names one of them: LLVM's TrailingObjects, using
               ParentType::OverloadToken with ParentType an alias of its
               base) is a template-name, as its uses in a derived class
               need ([temp.names]/3) */
            if (names.kind_of(names.current()) == ScopeKind::Class) {
                ScopeIndex in_base{};
                bool base_dependent = false;
                if (names.lookup_qualified(names.current(), name, in_base,
                                           base_dependent) ==
                    NameKind::TemplateName) {
                    kind = NameKind::TemplateName;
                    owned = in_base;
                } else if (names.declared_only_as_member_type_template(name)) {
                    /* (a base the parser does not resolve, a partial
                       specialization's: every member template of the name
                       read is a class or alias template) */
                    kind = NameKind::TemplateName;
                }
            }
        }
        if (kind != NameKind::NotDeclared && kind != NameKind::NamespaceName)
            names.declare(name, kind, owned, dependent);
    }
    return finish_node(SyntaxKind::UsingDeclarator, mark, first);
}

} // namespace cplusplus

} // extern "C++"
