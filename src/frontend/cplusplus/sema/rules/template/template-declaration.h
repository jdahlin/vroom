/*
 * template-declaration.h: [temp.pre] template-declarations: the templates they
 * declare and the members of class templates they define.
 */
#pragma once

namespace cplusplus::sema
{

/* the nested-name-specifier of what `declaration` declares: its declarator,
   or its class or enumeration (none: a name of the scope it is in) */
NestedNameSpecifier declared_qualifier(Context &context,
                                       SyntaxElement declaration);

class TemplateDeclarationRules
{
  public:
    explicit TemplateDeclarationRules(DeclarationRules &rules,
                                      const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    /* [dcl.fct]/18: the function or member function template that a
       declaration without a template-head of its own is when its
       parameter-declaration-clause has a placeholder (then analysed or
       reported here), and a member's body */
    struct AbbreviatedTemplate {
        bool declared = false;
        Optional<MemberFunctionBody> body;
    };
    /* [temp.pre] */
    void template_declaration(syntax::TemplateDeclaration written);
    Analysed<SyntaxElement> abbreviated_clause(SyntaxElement declaration);
    AbbreviatedTemplate abbreviated_template(SyntaxElement declaration);
    Optional<MemberFunctionBody> abbreviated_template(
        SyntaxElement declaration, SyntaxElement clause,
        const ScratchFrame<PlaceholderParameter> &placeholders);
    void deduction_guide(DeductionGuide written,
                         const ScratchFrame<TemplateParameter> &parameters,
                         const TemplateConstraints &constraints);
    bool names_class(SyntaxElement id);
    Function function_pattern(Template declared,
                              const DeclaratorMeaning &meaning,
                              ConstexprKind constexpr_kind, bool definition);
    /* [temp.mem]/1: a member template of the class being defined (its
       pattern's body, for the class's caller to analyse once the class is
       complete) */
    Optional<MemberFunctionBody>
    member_template(syntax::TemplateDeclaration written);
    Checked explicit_instantiation(ExplicitInstantiation written);
    Optional<SyntaxElement>
    sole_class_specifier(syntax::DeclSpecifierSeq specifiers);
    Checked may_instantiate(SyntaxElement at, Declaration named,
                            Explicitly before, bool qualified, bool definition);
    /* [temp.mem]/1: one template-head too many, `head` the first */
    Failed extraneous_member_head(SyntaxElement head);
    /* (member-definition.cpp) */
    Analysed<QualifiedRegion>
    member_region(syntax::NestedNameSpecifier written);
    void storage_outside_class(const DeclSpecifiers &specifiers, Class of,
                               DeclarationKind kind);
    void storage_of_specialization(const DeclSpecifiers &specifiers);
    Scope head_scope(Scope target);
    /* [temp.pre]: the template a declaration of this name declares, new
       or redeclared */
    Analysed<Template>
    template_named(SyntaxElement id, DeclarationKind templated,
                   const ScratchFrame<TemplateParameter> &parameters,
                   const TemplateConstraints &constraints, bool definition);
    /* [temp.over.link]/7: the function template a declaration with this
       template-head and declarator declares: an equivalent one declared
       before, or a new one, which overloads the others of the name */
    Analysed<Template>
    function_template_named(const DeclaratorMeaning &meaning,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints,
                            bool definition,
                            Optional<Scope> befriended_in = none_value);
    /* [temp.over.link]/7: whether `earlier` and the declaration of
       `meaning` with `parameters` are equivalent */
    Equivalence equivalent_function_template(
        Template earlier, const DeclaratorMeaning &meaning,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints, bool returns = true);
    /* [temp.over.link]/6 */
    Equivalence
    same_template_head(Template earlier,
                       const ScratchFrame<TemplateParameter> &parameters);
    [[gnu::cold]] Failed
    other_template_head(SyntaxElement id, Template earlier,
                        const ScratchFrame<TemplateParameter> &parameters);
    /* ... with the template-parameters of `earlier` and other constraints,
       in a type-constraint or the requires-clause */
    [[gnu::cold]] Context::OtherConstraints
    other_constraints(SyntaxElement id, Template earlier,
                      const ScratchFrame<TemplateParameter> &parameters,
                      const TemplateConstraints &constraints);
    [[gnu::cold]] static Failed
    constraints_differ(Context &context, Template earlier,
                       Context::OtherConstraints of);

  private:
    Checked no_c_linkage(syntax::TemplateDeclaration written,
                         SyntaxElement declaration,
                         const ScratchFrame<TemplateParameter> &parameters);
    void alias_template(syntax::AliasDeclaration written,
                        const ScratchFrame<TemplateParameter> &parameters,
                        const TemplateConstraints &constraints);
    /* [temp.mem]/1: whether the template-heads written, the last with
       `parameters`, are all of the classes that `declaration`'s
       declarator-id is a member of */
    Analysed<bool>
    heads_of_classes(SyntaxElement declaration,
                     const ScratchFrame<TemplateParameter> &parameters);
    void
    templated_declaration(SyntaxElement declaration,
                          const ScratchFrame<TemplateParameter> &parameters,
                          const TemplateConstraints &constraints);
    bool named_as_class(SyntaxElement id);
    Optional<MemberFunctionBody>
    templated_member(SyntaxElement declaration,
                     const ScratchFrame<TemplateParameter> &parameters,
                     const TemplateConstraints &constraints);
    bool extraneous_head(syntax::TemplateDeclaration outer);
    Checked explicitly_instantiated_function(SimpleDeclaration written,
                                             Type returns,
                                             const DeclSpecifiers &specifiers,
                                             bool definition);
    Optional<MemberFunctionBody>
    member_function_template(syntax::FunctionDefinition d,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints);
    void member_template_declaration(
        syntax::MemberSimpleDeclaration d, SyntaxElement one,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints);
    Optional<MemberFunctionBody> member_function_template_declared(
        SyntaxElement leading, syntax::DeclSpecifierSeq specifiers,
        SyntaxElement declarator,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints, SyntaxElement requires_clause,
        bool definition, SyntaxElement initializer = SyntaxElement());
    Checked
    static_overload_allowed(const DeclaratorMeaning &meaning,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints,
                            bool is_static);
    Checked template_overloads_by_object(
        SyntaxElement id, Template earlier, const DeclaratorMeaning &meaning,
        const ScratchFrame<TemplateParameter> &parameters);
    /* [temp.mem]/1: `inner`, a member template below another head `outer` */
    Optional<MemberFunctionBody>
    nested_member_template(syntax::TemplateDeclaration outer,
                           syntax::TemplateDeclaration inner);
    /* [temp.pre]/2: the declaration a template-declaration templates */
    void templated_simple_declaration(
        syntax::SimpleDeclaration written,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints);
    /* [temp.static]/1: of a class template's static data member (the
       member function it may name instead is defined, never redeclared) */
    Checked static_member_definition(syntax::SimpleDeclaration written,
                                     QualifiedId id,
                                     syntax::InitDeclaratorParts parts);
    Failures
    no_member_defaults(const ScratchFrame<TemplateParameter> &parameters);
    Analysed<bool> own_head(QualifiedRegion region, SyntaxElement at);
    Checked function_template_storage(const DeclSpecifiers &specifiers,
                                      bool qualified);
    void
    qualified_class_template(syntax::ClassSpecifier written, ClassHeadName name,
                             syntax::DeclSpecifierSeq specifiers,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints);
    bool encloses_primary(SimpleTemplateId id, QualifiedRegion region);
    void qualified_partial_declaration(
        syntax::ElaboratedClassSpecifier written, SimpleTemplateId id,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints);
    void declare_partial(Template of, SimpleTemplateId id,
                         const ScratchFrame<TemplateParameter> &parameters,
                         const TemplateConstraints &constraints);
    void templated_function_definition(
        syntax::FunctionDefinition written,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints);
    /* one whose template-head is the function template's own, in the scope
       of its parameters; `declared_in`: that of its declarator, a
       member's within its class */
    void function_template_definition(
        syntax::FunctionDefinition written,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints, Scope declared_in, bool qualified);
    /* [temp.class] */
    void class_template(syntax::DeclSpecifierSeq specifiers,
                        const ScratchFrame<TemplateParameter> &parameters,
                        const TemplateConstraints &constraints);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema
