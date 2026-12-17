/*
 * sema/template.h: [temp]: templates.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_TEMPLATE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_TEMPLATE_H

namespace cplusplus::sema
{

/* [temp]: a template, by its record; records are complete when added */
class Template
{
  public:
    Template() = default;
    TemplateRef ref() const
    {
        return id;
    }
    friend bool operator==(Template a, Template b)
    {
        return a.id == b.id;
    }
    EntityIndex entity() const;
    EntityIndex name() const;
    /* [temp.pre]: a class template, an alias template */
    bool class_template() const;
    bool alias_template() const;
    uint32_t parameter_count() const;
    /* the template-declaration, and the one that defines it, if any */
    SyntaxRef declaration() const;
    SyntaxRef definition() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    Template(const SemanticAnalysis &context, TemplateRef record)
        : analysis(&context), id(record)
    {
    }
    const SemanticAnalysis *analysis{};
    TemplateRef id;
};

inline EntityIndex Template::entity() const
{
    return analysis->function_templates[id].entity;
}
inline EntityIndex Template::name() const
{
    return analysis->function_templates[id].name;
}
inline bool Template::class_template() const
{
    return analysis->function_templates[id].is_class;
}
inline bool Template::alias_template() const
{
    return analysis->function_templates[id].is_alias;
}
inline uint32_t Template::parameter_count() const
{
    return analysis->function_templates[id].parameter_count;
}
inline SyntaxRef Template::declaration() const
{
    return analysis->function_templates[id].declaration;
}
inline SyntaxRef Template::definition() const
{
    return analysis->function_templates[id].definition;
}

} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(TemplateName, template_name,
              x.kind == Entity::Kind::TemplateEntity)

inline sema::Template
sema::TemplateName::record(const SemanticAnalysis &analysis) const
{
    return analysis.as_template(id).value();
}

inline Optional<sema::Template>
SemanticAnalysis::as_template(EntityIndex e) const
{
    if (!e || !entity_table[e].template_record)
        return {};
    return sema::Template(*this, entity_table[e].template_record);
}
inline sema::Template
SemanticAnalysis::new_template(const FunctionTemplate &record)
{
    function_templates.append(record);
    return {*this, TemplateRef::at(function_templates.size() - 1)};
}

} // namespace cplusplus

#endif
