/*
 * sema/function-template.h: templates in semantic analysis ([temp]):
 * FunctionTemplate, one template record.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_TEMPLATE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_TEMPLATE_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

/*
 * [temp]: one template (function, class, variable, alias, concept, or
 * template template-parameter), as semantic analysis sees it: a checked
 * handle of the context and its TemplateRef.
 */
class FunctionTemplate
{
  public:
    FunctionTemplate() = default;
    TemplateRef ref() const
    {
        return id;
    }
    friend bool operator==(FunctionTemplate a, FunctionTemplate b)
    {
        return a.id == b.id;
    }
    const SemanticAnalysis::FunctionTemplate &record() const
    {
        return analysis->function_templates[id.index()];
    }
    EntityIndex entity() const
    {
        return record().entity;
    }
    SyntaxRef declaration() const
    {
        return record().declaration;
    }
    SyntaxRef definition() const
    {
        return record().definition;
    }
    SyntaxRef declarator() const
    {
        return record().declarator;
    }
    uint32_t parameter_count() const
    {
        return record().parameter_count;
    }
    bool is_class() const
    {
        return record().is_class;
    }
    bool is_alias() const
    {
        return record().is_alias;
    }
    bool is_variable() const
    {
        return record().is_variable;
    }
    bool is_concept() const
    {
        return record().is_concept;
    }
    bool is_parameter() const
    {
        return record().is_parameter;
    }
    TemplateRef primary() const
    {
        return record().primary;
    }
    TemplateRef guide_of() const
    {
        return record().guide_of;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    FunctionTemplate(const SemanticAnalysis &context, TemplateRef t)
        : analysis(&context), id(t)
    {
    }
    const SemanticAnalysis *analysis{};
    TemplateRef id;
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline Optional<sema::FunctionTemplate>
SemanticAnalysis::as_template(TemplateRef t) const
{
    if (!t || t.index() >= function_templates.size())
        return {};
    return sema::FunctionTemplate(*this, t);
}

inline sema::FunctionTemplate SemanticAnalysis::template_of(TemplateRef t) const
{
    return sema::FunctionTemplate(*this, t);
}

} // namespace cplusplus

#endif
