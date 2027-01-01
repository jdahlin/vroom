/*
 * classes.h: [class.pre], [class.name] the class a class-specifier
 * defines, or an elaborated-type-specifier names or declares.
 */
#pragma once

namespace cplusplus::sema
{

class ClassRules
{
  public:
    explicit ClassRules(DeclarationRules &rules,
                        const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    /* what must hold of a class's members before it is laid out */
    static Checked flexible_array_members(Context &context, Class defined);
    /* `among`: the decl-specifier-seq it is written in, whose GNU attributes
       after it are the class's too */
    Analysed<Class> class_specifier(syntax::ClassSpecifier written,
                                    Optional<Template> pattern_of,
                                    SyntaxElement among);
    [[nodiscard]] Checked class_attributes(syntax::ClassSpecifier written,
                                           AttributeEffects &effects,
                                           Optional<Template> pattern_of,
                                           SyntaxElement among);
    /* (`id` its name there) */
    Checked template_attributes(SyntaxElement at, SyntaxElement id, Template of,
                                bool definition, AttributeEffects &effects);
    Checked attributes_after_definition(SyntaxElement at, Declaration defined,
                                        const SymbolAttributes &asked);
    /* #pragma vtordisp's effect on a class or class template that the
       declaration of the name `id` does not define */
    void note_displacement(SyntaxElement id, Declaration declared);
    /* tells that `written`, which names `named`, would declare it anew in a
       unit without the declaration found */
    void would_declare(syntax::ElaboratedClassSpecifier written, Class named);
    /* the class an elaborated-type-specifier names or declares
       (`declaration_alone`: the whole declaration, no declarator) */
    Analysed<Type> elaborated_class(syntax::ElaboratedClassSpecifier written,
                                    bool declaration_alone);
    Analysed<Optional<Type>>
    elaborated_class_found(syntax::ElaboratedClassSpecifier written,
                           ClassKey key);
    Analysed<Class> class_body(syntax::ClassSpecifier written, Class defined);
    Analysed<Type> base_class_type(const syntax::BaseSpecifierParts &parts);

  private:
    ConstructionDisplacement displacement(SyntaxElement at);
    ConstructionDisplacement displacement(SyntaxElement at,
                                          Declaration declared);
    static void members_named_as_class(Context &context, Class defined);
    /* [class.nest]/3: `class X::Y { ... }` */
    Analysed<Class> member_class_definition(syntax::ClassSpecifier written,
                                            ClassKey key,
                                            const AttributeEffects &effects);
    void preferred_names(Template of, const AttributeEffects &effects);
    Checked same_alignment(SyntaxElement at, Class of,
                           const AttributeEffects &effects);
    Checked base_clause(Class derived, BaseClause written);
    Checked base_specifier(Class derived,
                           const syntax::BaseSpecifierParts &parts,
                           OwnedArray<DependentBaseRecord> &dependent,
                           uint32_t &written_before);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema
