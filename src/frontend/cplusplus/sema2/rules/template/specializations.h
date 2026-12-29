/*
 * specializations.h: [temp.expl.spec], [temp.class.spec] explicit and partial
 * specializations.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class SpecializationRules
{
  public:
    explicit SpecializationRules(DeclarationRules &rules,
                                 const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    /* the parts of an explicit specialization's one declarator */
    struct SpecializationDeclarator {
        SyntaxElement declarator, initializer, gnu;
    };
    /* [temp.expl.spec], [temp.explicit]/4: the function template
       specialization a declaration of `meaning` names (its declarator-id a
       template-name or template-id), its arguments deduced from the
       declared type ([temp.deduct.decl]); made with `own`'s properties
       when new, and only of a template whose namespace `here` is (when
       given: the templates elsewhere are not matched, nothing is made of
       them).  `matches` counts the templates it matches: the caller
       judges none or several.  `granting`: of a friend declaration's class,
       whose scope its arguments are read in */
    struct NamedSpecialization {
        SyntaxElement id;
        Name name;
        Optional<Function> chosen;
        uint32_t matches = 0;
    };
    /* ... of an explicit specialization or instantiation: [temp.spec]/6:
       "The usual access checking rules do not apply" */
    Checked specialized_arguments(Template of,
                                  const ScratchFrame<SyntaxElement> &written,
                                  SyntaxElement at,
                                  ScratchFrame<TemplateArgument> *out,
                                  bool leading = false);
    bool kept_by_class_template(Template of);
    /* (in a class, a function's definition waits for the class to be
       complete: `body`) */
    Checked explicit_specialization(ExplicitSpecialization written,
                                    Optional<MemberFunctionBody> &body);
    Checked template_headers(Scope member_of, bool templated, SyntaxElement at);
    Checked partial_class_specialization(
        syntax::ClassSpecifier written, SimpleTemplateId id,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints, SyntaxElement among);
    Analysed<Template> specialized_template(SimpleTemplateId id,
                                            DeclarationKind kind);
    Analysed<Template>
    partial_specialization(Template of, SimpleTemplateId id,
                           const ScratchFrame<TemplateParameter> &parameters,
                           const TemplateConstraints &constraints,
                           bool defines = true);
    Checked specialized_in_scope(Template of, SyntaxElement name,
                                 const char *form = "specialization");
    Analysed<NamedSpecialization> named_specialization(
        const DeclaratorMeaning &meaning, Optional<SpecializationDeclared> own,
        Optional<Scope> here,
        Optional<CheckedSpan<const TemplateArgument>> made = {},
        Optional<Class> granting = {});
    static bool in_namespace_of(Scope here, Declaration d);
    bool respecializes(Template earlier) const;

    /* [impl.clang]: no_specializations refuses it */
    Checked may_specialize(SyntaxElement at, Template of);

  private:
    Checked specialized_declaration(ExplicitSpecialization written,
                                    Optional<MemberFunctionBody> &body);
    bool dependent(Specialization made);
    Checked
    explicit_class_specialization(SyntaxElement class_keyword,
                                  Optional<syntax::ClassSpecifier> written,
                                  NestedNameSpecifier qualifier,
                                  SimpleTemplateId id, SyntaxElement among);
    Checked explicit_member_class_specialization(
        SyntaxElement class_keyword, Optional<syntax::ClassSpecifier> written,
        NestedNameSpecifier qualifier, SyntaxElement id, SyntaxElement among);
    Checked
    explicit_function_specialization(FunctionDefinition written,
                                     Optional<MemberFunctionBody> &deferred);
    Checked abbreviated_specialization(ExplicitSpecialization written,
                                       SyntaxElement declared);
    Checked explicit_type_specialization(syntax::DeclSpecifierSeq specifiers,
                                         SyntaxElement at);
    Checked
    explicit_enumeration_specialization(const syntax::EnumHeadParts &head,
                                        Optional<EnumSpecifier> written);
    Checked explicit_specialization_declaration(SimpleDeclaration written);
    Checked explicit_member_specialization_declaration(
        syntax::MemberSimpleDeclaration written,
        const ScratchFrame<SyntaxElement> &declarators);
    Checked
    specialization_declarator(syntax::DeclSpecifierSeq written_specifiers,
                              AttributeSpecifierSeq attributes,
                              const SpecializationDeclarator &parts,
                              SyntaxElement written);
    Analysed<Scope> specialized_in(SyntaxElement declarator);
    Checked specialized_typeless(const DeclSpecifiers &specifiers,
                                 const DeclaratorMeaning &meaning,
                                 Scope target);
    Analysed<Function> specialized_function(const DeclaratorMeaning &meaning,
                                            const DeclSpecifiers &specifiers);
    Checked specialized_static_member(const DeclaratorMeaning &meaning,
                                      const DeclSpecifiers &specifiers,
                                      SyntaxElement initializer);
    bool specializes_member_template() const;
    Checked specialized_member(const DeclaratorMeaning &meaning,
                               CheckedSpan<const Declaration> found,
                               NamedSpecialization &named);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema2
