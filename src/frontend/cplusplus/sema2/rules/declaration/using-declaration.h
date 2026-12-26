/*
 * using-declaration.h: [namespace.udecl], [namespace.udir], [enum.udecl]
 * using-declarations of namespaces, blocks and classes, using-directives and
 * namespace aliases.
 */
#pragma once

#include "declarations.h"

namespace cplusplus::sema2
{

class UsingRules
{
  public:
    explicit UsingRules(Context &context) : context(context)
    {
    }
    /* [namespace.udecl]: a using-declaration outside a class */
    Checked using_declaration(UsingDeclaration written);
    Checked using_directive(UsingDirective written);
    Checked enumerators_used(Enumeration named, Location at,
                             Optional<MemberAccessGiven> member);
    Checked enumerator_used(Enumerator e, Location at,
                            Optional<MemberAccessGiven> member);
    bool record_member_enumerator_using(
        const Context::MemberEnumeratorUsing &written);
    Checked namespace_alias_definition(NamespaceAliasDefinition written);
    /* ... in a member-specification */
    Checked member_using_declaration(UsingDeclaration written,
                                     MemberAccessGiven access);
    /* [temp.inst]/3: `member`, a using-declarator of the pattern, of the
       base class `base` of `made`, whose scope is current */
    Checked instantiated_using(Class made, Declaration member, Type qualifier,
                               Optional<Type> converts_to);
    Type converting_qualifier(Type qualifier, Name name, Type to);
    /* [namespace.udecl]/14: a base's function template that `t`, just
       declared in this class, is equivalent to is hidden */
    Checked hide_equivalent_templates(Location at, Template t);

  private:
    /* a using-declarator of an enumerator in a class: `qualifier` its
       nested-name-specifier's owner */
    Checked member_enumerator_declarator(Location at, Enumerator e,
                                         Optional<DeclarationIndex> qualifier,
                                         MemberAccessGiven access);
    bool names_enumerator(Class base, Name name, Location at);
    /* [namespace.udecl]/5: "A using-declaration shall not name a
       template-id." (clang's words) */
    [[nodiscard]] Failed template_id_named(UsingDeclarator written);
    /* (none: one was there already) */
    Analysed<Optional<Declaration>> unresolved_introduced(Location at,
                                                          Name name);
    /* the attributes after a using-declarator that `listed` keeps and
       those before its declaration, but
       using_if_exists none that would change something: whether it is
       there */
    Analysed<bool> using_if_exists(const syntax::ListedUsing &listed,
                                   const AttributeEffects &leading);
    Checked using_declarator(UsingDeclarator written, bool typename_,
                             bool if_exists);
    Checked member_using_declarator(UsingDeclarator written,
                                    MemberAccessGiven access, bool pack,
                                    bool if_exists);
    /* the members `name` of `base`, a base class of the class whose scope is
       current, introduced in it */
    Checked introduce_members(Location at, Class base, Name name,
                              bool typename_, MemberAccessGiven access,
                              Optional<Type> conversion = none_value,
                              bool if_exists = false);
    /* (none: it was there already) */
    Analysed<Optional<Declaration>> introduce(Location id, Declaration target);
    Context &context;
};

} // namespace cplusplus::sema2
