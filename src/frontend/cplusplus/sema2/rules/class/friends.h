/*
 * friends.h: [class.friend], [temp.friend] friend declarations: of
 * classes, functions, and the templates of either.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class Substitution;

class FriendRules
{
  public:
    explicit FriendRules(DeclarationRules &rules,
                         const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    /* [class.friend] (friends.cpp) */
    void friend_declaration(syntax::MemberSimpleDeclaration written, Type type,
                            const DeclSpecifiers &flags,
                            const ScratchFrame<SyntaxElement> &declarators);
    Analysed<Function> friend_function(const DeclaratorMeaning &meaning,
                                       Class befriending,
                                       const DeclSpecifiers &flags,
                                       bool defines = false);
    Analysed<Type> friend_class(syntax::ElaboratedClassSpecifier written);
    /* [temp.friend]/5: a friend that is a member of a dependent class, whose
       head has `parameters` */
    void unsupported_friend(SyntaxElement at, Type of,
                            const ScratchFrame<TemplateParameter> &parameters,
                            bool is_class);
    /* [temp.friend]: `template<...> friend class X;`, X a class template
       declared before */
    void
    friend_class_template(syntax::DeclSpecifierSeq specifiers,
                          const ScratchFrame<TemplateParameter> &parameters,
                          const TemplateConstraints &constraints);
    Optional<MemberFunctionBody>
    friend_function_template(const DeclaratorMeaning &meaning,
                             Optional<Scope> region,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints,
                             const DeclSpecifiers &specifiers, bool definition);
    void friend_types(ClangFriendTypeDeclaration written);
    void templated_friend_types(ClangFriendTypeDeclaration written,
                                const ScratchFrame<TemplateParameter> &own);
    /* [temp.inst]/3 (friends.cpp) */
    Checked instantiated_friend(Substitution &substitution, Class made,
                                Declaration member);

  private:
    bool befriends_implicit_member(SyntaxElement id,
                                   const DeclaratorMeaning &meaning,
                                   Scope region, ConstexprKind written);
    Checked only_friend_declaration(SyntaxElement id, Function earlier,
                                    ParameterList parameters);
    void qualified_friend_class_template(
        Class befriending, syntax::ElaboratedClassSpecifier written,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints);
    void
    befriend_class_template(Class befriending, Template found, SyntaxElement id,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints);
    void
    qualified_friend_template(const DeclaratorMeaning &meaning, Scope region,
                              const ScratchFrame<TemplateParameter> &parameters,
                              const TemplateConstraints &constraints,
                              ConstexprKind constexpr_, bool definition,
                              bool of_template);
    void befriend_type(SyntaxElement written, Type type);
    Failed unmatched_friend(SyntaxElement id, Name name);
    void friend_member(SyntaxElement written, SyntaxElement id, Type type,
                       const DeclSpecifiers &flags);
    Checked friend_arguments(const DeclaratorMeaning &meaning, Scope region,
                             bool dependent_class,
                             OwnedArray<TemplateArgument> &given);
    Failed unmatched(SyntaxElement id, const DeclaratorMeaning &meaning,
                     Scope region);
    Analysed<Optional<Function>>
    befriend_named(Class befriending, Scope region, bool of_region,
                   const DeclaratorMeaning &meaning, SyntaxElement id,
                   Optional<CheckedSpan<const TemplateArgument>> given);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema2
