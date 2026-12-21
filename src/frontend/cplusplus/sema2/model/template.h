/*
 * template.h: [temp.pre] the semantic model's templates
 * (doc/PLAN-sema2.md).  A Template is the family its template-declarations
 * declare; what it declares (a function, a variable) is its templated
 * kind.  Templates generate no code until instantiated ([temp.inst]).
 */
#pragma once

#include "declaration.h"
#include "type.h"
#include "iterator.h"

namespace cplusplus::sema2
{

/* [temp.param]/1: the three kinds of template-parameter */
enum class TemplateParameterKind : uint8_t {
    Type,     /* type-parameter */
    NonType,  /* parameter-declaration */
    Template, /* type-parameter with a template-head */
};

/* [temp.param]: one template-parameter of a template-head */
struct TemplateParameter {
    TemplateParameterKind kind{};
    /* [temp.param]/2: its identifier, when it has one */
    Optional<Name> name;
    Location where;
    /* its depth and place among its template-head's parameters */
    TemplateParameterPosition position;
    /* [temp.param]/6: a non-type parameter's type (adjusted, /10) */
    StoredType type;
    /* [temp.param]/18: a template parameter pack */
    bool pack = false;
    /* [temp.param]/12: where its default template-argument is, from this
       declaration or a prior one ([temp.param]/13) */
    Optional<Location> default_argument;
};

class Template : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Template)
    Template(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [temp.pre]/1: what the family's members are */
    DeclarationKind templated() const;
    /* [temp.param]: its template-parameters, in order */
    uint32_t parameter_count() const;
    TemplateParameter parameter(uint32_t i) const;
    using Parameters =
        Positions<Template, TemplateParameter, &Template::parameter,
                  &Template::parameter_count>;
    Parameters parameters() const
    {
        return Parameters(*this);
    }
};

} // namespace cplusplus::sema2
