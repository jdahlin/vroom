/*
 * template-arguments.h: [temp.arg], [temp.names] a template-id's arguments, as they
 * are written, and what it names.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class TemplateArgumentRules
{
  public:
    explicit TemplateArgumentRules(DeclarationRules &rules)
        : rules(rules), context(rules.context)
    {
    }
    /* how many of `of`'s parameters after the first `first` take default
       arguments where a template-id gives `written` */
    static uint16_t
    defaulted_arguments(Template of, const ScratchFrame<SyntaxElement> &written,
                        uint32_t first = 0);
    /* [temp.arg]: the template-arguments `written` (of
       template_argument_items) for `of`'s parameters, appended to `out`
       (`first`: the count of the first parameters' arguments, already its last) */
    /* (`leading`: the first arguments alone may be written, a function
       template's explicit ones, [temp.arg.explicit]/3) */
    Checked template_arguments(Template of,
                               const ScratchFrame<SyntaxElement> &written,
                               SyntaxElement at,
                               ScratchFrame<TemplateArgument> *out,
                               bool leading = false, uint32_t first = 0);
    /* [temp.names]/4 (clang's words): `<` after a member of a dependent
       type is a template-argument-list only after template */
    static Checked after_template_keyword(Context &context, SyntaxElement name);
    /* [temp.dep]: the name `written` as a member of the dependent type
       `qualifier` (the placeholder: of a dependent object), a
       DependentName type */
    Analysed<Type> written_member_name(Type qualifier,
                                       syntax::UnqualifiedName written);
    /* [temp.arg]/1: the arguments `list` of a template-id whose template
       is not known yet (a name of a dependent type or object), each read
       by its written form, kept as one list
       (Specializations::pack) */
    /* (`of`, a template that took them: each is read as the kind of its
       parameter, still unconverted) */
    Analysed<SpecializationIndex>
    dependent_arguments(SyntaxElement list, Optional<Template> of = none_value);
    /* [temp.names]/1: the class a class template's template-id names */
    Analysed<Type> template_id_type(SimpleTemplateId written,
                                    Optional<AliasAlignment &> alias = {});
    Analysed<Type> builtin_template_id(SimpleTemplateId written);
    /* (`written_as`: of an alias template with dependent arguments, the
       template-id itself) */
    Analysed<Type>
    template_id_type(SimpleTemplateId written, Template of,
                     Optional<AliasAlignment &> alias = {},
                     Optional<Optional<SpecializationIndex> &> written_as = {});
    /* [dcl.ambig.res]/2: the type `written`, read as an expression where the
       grammar alone does not say what X::Y is, names (none: no type) */
    Analysed<Optional<Type>> member_type_named(SyntaxElement written);
    /* [temp.arg.template]/1: the template a template-argument names */
    Analysed<TemplateArgument>
    template_template_argument(SyntaxElement written);

  private:
    /* [temp.param] */
    /* [temp.arg]: one template-argument, for `of`'s parameter `i`; `as`,
       the kind to read it as, whatever `of` and `unknown` say */
    Checked braced_template_argument(Optional<Template> of, uint32_t i,
                                     BracedInitList argument, bool unknown,
                                     ScratchFrame<TemplateArgument> &out);
    Checked template_argument(Optional<Template> of, uint32_t i,
                              SyntaxElement argument, bool unknown,
                              ScratchFrame<TemplateArgument> &out,
                              Optional<TemplateParameterKind> as = none_value);
    DeclarationRules &rules;
    Context &context;
};

} // namespace cplusplus::sema2
