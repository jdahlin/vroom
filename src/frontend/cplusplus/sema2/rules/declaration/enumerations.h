/*
 * enumerations.h: [dcl.enum] the enumeration an enum-specifier defines, an
 * opaque-enum-declaration declares or an elaborated-enum-specifier names.
 */
#pragma once

#include "declarations.h"

namespace cplusplus::sema2
{

class EnumerationRules
{
  public:
    explicit EnumerationRules(DeclarationRules &rules,
                              const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    /* ... and its enumerator-list's */
    Analysed<Enumeration> member_enumeration_definition(EnumSpecifier written);
    /* [dcl.enum]/3 */
    Checked opaque_enum_declaration(OpaqueEnumDeclaration written);
    Checked using_enum_declaration(UsingEnumDeclaration written,
                                   Optional<MemberAccessGiven> member = {});
    /* [dcl.enum]: the enumeration an enum-specifier defines, an
       opaque-enum-declaration declares or an elaborated-enum-specifier
       names */
    Analysed<Type> enum_specifier(EnumSpecifier written);
    Analysed<Type> elaborated_enumeration(ElaboratedEnumSpecifier written);
    Analysed<Type> friend_enumeration(ElaboratedEnumSpecifier written);
    Analysed<FundamentalType> enum_base(SyntaxElement base, bool scoped,
                                        Optional<Type> &dependent);

  private:
    Analysed<Enumeration> enumeration_named(ElaboratedEnumSpecifier written,
                                            bool using_enum);
    Analysed<Enumeration>
    enumeration_of_template_id(ElaboratedEnumSpecifier written);
    void elaborated_enum_key(SyntaxElement key);
    Analysed<Enumeration> enumeration_head(const syntax::EnumHeadParts &head,
                                           bool defining);
    Checked redeclares(const syntax::EnumHeadParts &head, FundamentalType fixed,
                       Optional<Type> dependent, Enumeration earlier,
                       bool defining);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema2
