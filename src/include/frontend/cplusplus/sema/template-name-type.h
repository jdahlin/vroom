/*
 * sema/template-name-type.h: the handle of the entity that names a template
 * ([temp.pre]); its record is sema::Template.  Included by sema.h above
 * semantic_analysis; inline definitions in sema/template.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_TEMPLATE_NAME_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_TEMPLATE_NAME_TYPE_H

namespace cplusplus::sema
{

class Template;

/* [temp.pre]: the entity a template declares */
class TemplateName : public Declared
{
  public:
    TemplateName() = default;
    friend bool operator==(TemplateName a, TemplateName b)
    {
        return a.id == b.id;
    }
    /* its record, which it has (checked) */
    Template record(const SemanticAnalysis &analysis) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

} // namespace cplusplus::sema

#endif
