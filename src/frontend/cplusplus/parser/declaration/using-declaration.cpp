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
#include "../../cplusplus-internal.h"

namespace cplusplus
{

node_index parser::using_declaration()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* using */
    if (!comma_list(
            syntax_kind::using_declarator_list, [this] { using_declarator(); },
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
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the using-declaration", "namespace.udecl");
    return finish_node(syntax_kind::using_declaration, mark, first);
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
node_index parser::using_declarator()
{
    size_t mark = begin_node();
    token_index first = position;
    bool typename_ = accept(standard_keyword::typename_);
    scope_index scope = 0;
    bool known = false;
    node_index qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!qualifier)
        return expected("a nested-name-specifier", "namespace.udecl");
    /* the unqualified-id's own template-id would overwrite it */
    uint32_t qualifier_name = last_qualifier_name;
    /* unqualified-id: no template keyword before it */
    if (at(standard_keyword::template_))
        return expected("an unqualified-id after the nested-name-specifier",
                        "namespace.udecl");
    uint32_t name = 0;
    if (at(standard_keyword::operator_)) {
        operator_unqualified_id();
        if (failed())
            return 0;
    } else if (at(preprocessing_op_or_punc::TILDE)) {
        size_t tilde_mark = begin_node();
        token_index tilde_first = position;
        add_token();
        if (at(standard_keyword::decltype_))
            return beyond_this_step();
        if (!at_identifier())
            return expected("a type-name after '~'", "expr.prim.id.unqual");
        add_token();
        finish_node(syntax_kind::unqualified_id, tilde_mark, tilde_first);
    } else if (at_identifier()) {
        name = tokens.identifier(position);
        add_token();
    } else {
        return expected("an unqualified-id", "namespace.udecl");
    }
    /* [namespace.udecl]/5: "A using-declarator shall not name a
       template-id." */
    if (at(preprocessing_op_or_punc::LESS))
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
                       names.kind_of(names.current()) == scope_kind::class_;
    if (name && !constructor) {
        name_kind kind = name_kind::not_declared;
        scope_index owned = 0;
        bool dependent = false;
        if (typename_) {
            kind = name_kind::type_name;
            /* [temp.dep.type]/9: a type named through a dependent
               nested-name-specifier is dependent */
            dependent = qualifier_dependent;
        } else if (known) {
            kind = names.lookup_qualified(scope, name, owned, dependent);
        } else if (qualifier_dependent) {
            /* [temp.dep.type]/6, [temp.res]/4: what a dependent base's
               member is, the parser cannot tell, but it names no type
               without typename: it is declared as something that is no
               type, as a call of it in a member's body needs */
            kind = name_kind::other;
            dependent = true;
            /* a member template the class's bases declare (the qualifier
               names one of them: LLVM's TrailingObjects, using
               ParentType::OverloadToken with ParentType an alias of its
               base) is a template-name, as its uses in a derived class
               need ([temp.names]/3) */
            if (names.kind_of(names.current()) == scope_kind::class_) {
                scope_index in_base{};
                bool base_dependent = false;
                if (names.lookup_qualified(names.current(), name, in_base,
                                           base_dependent) ==
                    name_kind::template_name) {
                    kind = name_kind::template_name;
                    owned = in_base;
                } else if (names.declared_only_as_member_type_template(name)) {
                    /* (a base the parser does not resolve, a partial
                       specialization's: every member template of the name
                       read is a class or alias template) */
                    kind = name_kind::template_name;
                }
            }
        }
        if (kind != name_kind::not_declared &&
            kind != name_kind::namespace_name)
            names.declare(name, kind, owned, dependent);
    }
    return finish_node(syntax_kind::using_declarator, mark, first);
}

} // namespace cplusplus
