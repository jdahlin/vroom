/*
 * sema/specialization.h: [temp.spec]: specializations.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_SPECIALIZATION_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_SPECIALIZATION_H

namespace cplusplus::sema
{

/* [temp.spec]: a specialization, by its instantiation record */
class Specialization
{
  public:
    Specialization() = default;
    InstantiationRef ref() const
    {
        return id;
    }
    friend bool operator==(Specialization a, Specialization b)
    {
        return a.id == b.id;
    }
    /* what it declares, and the template it is a specialization of */
    EntityIndex entity() const;
    EntityIndex template_entity() const;
    uint32_t argument_count() const;
    /* [temp.expl.spec] */
    bool explicit_specialization() const;
    bool defined() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    Specialization(const SemanticAnalysis &context, InstantiationRef record)
        : analysis(&context), id(record)
    {
    }
    const SemanticAnalysis *analysis{};
    InstantiationRef id;
};

inline EntityIndex Specialization::entity() const
{
    return analysis->instantiations[id].specialization;
}
inline EntityIndex Specialization::template_entity() const
{
    return analysis->index_of(analysis->instantiations[id].template_entity);
}
inline uint32_t Specialization::argument_count() const
{
    return analysis->instantiations[id].argument_count;
}
inline bool Specialization::explicit_specialization() const
{
    return analysis->instantiations[id].explicit_specialization;
}
inline bool Specialization::defined() const
{
    return analysis->instantiations[id].defined;
}

} // namespace cplusplus::sema

namespace cplusplus
{

inline Optional<sema::Specialization>
SemanticAnalysis::as_specialization(EntityIndex e) const
{
    if (!e || !entity_table[e].instantiation)
        return {};
    return sema::Specialization(*this, entity_table[e].instantiation);
}
inline sema::Specialization
SemanticAnalysis::new_specialization(const InstantiationRecord &record)
{
    instantiations.append(record);
    return {*this, InstantiationRef::at(instantiations.size() - 1)};
}

} // namespace cplusplus

#endif
