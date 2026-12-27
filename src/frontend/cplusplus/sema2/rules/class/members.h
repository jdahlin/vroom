/*
 * members.h: [class.mem] a class definition's member-declarations.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class MemberRules
{
  public:
    /* `deferred`: DeclarationPlace::deferred, of a class being defined */
    explicit MemberRules(DeclarationRules &rules,
                         Optional<DeferredMembers &> deferred = {})
        : rules(rules), context(rules.context), deferred(deferred)
    {
    }
    /* [class.mem] */
    void member_specification(syntax::MemberSpecification written,
                              ScratchFrame<MemberFunctionBody> *bodies);
    Checked overloads_by_object(SyntaxElement id, Function earlier,
                                ParameterList parameters, bool static_);

  private:
    void member_function_definition(syntax::FunctionDefinition written,
                                    ScratchFrame<MemberFunctionBody> *bodies);
    void constructor_declaration(syntax::MemberSimpleDeclaration written);
    Analysed<Function> member_function(const DeclaratorMeaning &meaning,
                                       Type returns,
                                       ConstexprSpecifier constexpr_,
                                       bool static_,
                                       VirtualSpecifiers virtuals = {});
    void member_declaration(syntax::MemberSimpleDeclaration written);
    Checked bit_field(const syntax::MemberDeclaratorParts &parts, Type type,
                      const DeclSpecifiers &flags,
                      const SymbolAttributes &asked);
    void property_member(DeclaratorMeaning meaning, Type type,
                         const DeclSpecifiers &flags,
                         const syntax::MemberDeclaratorParts &parts);
    void member_declarator(SyntaxElement member, SyntaxElement requires_clause,
                           Type type, const DeclSpecifiers &flags);
    /* ... each kind of member */
    void member_bit_field(SyntaxElement member, SyntaxElement gnu,
                          AttributeEffects own,
                          const syntax::MemberDeclaratorParts &parts, Type type,
                          const DeclSpecifiers &flags);
    void member_function_declarator(const DeclaratorMeaning &meaning,
                                    const DeclSpecifiers &flags,
                                    const VirtualSpecifiers &virtuals);
    void static_member_declarator(const DeclaratorMeaning &meaning,
                                  const syntax::MemberDeclaratorParts &parts,
                                  const DeclSpecifiers &flags);
    void data_member_declarator(const DeclaratorMeaning &meaning,
                                const syntax::MemberDeclaratorParts &parts,
                                const DeclSpecifiers &flags);
    Analysed<DataMember> data_member(SyntaxElement id, Type type,
                                     bool mutable_);
    DeclarationRules &rules;
    Context &context;
    const Optional<DeferredMembers &> deferred;
};

} // namespace cplusplus::sema2
