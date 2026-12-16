/*
 * sema/class.h: classes in semantic analysis ([class]): Class, one class.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

/*
 * [class]: one class, as the analysis sees it: a checked handle of the
 * context and the entity (small, passed by value; records store the
 * EntityIndex).  Only SemanticAnalysis::as_class (a check of the entity's
 * kind) makes one, so a function taking a Class checks nothing.
 */
class Class
{
  public:
    Class() = default;
    EntityIndex index() const
    {
        return id;
    }
    friend bool operator==(Class a, Class b)
    {
        return a.id == b.id;
    }
    QualifiedType type() const
    {
        return analysis->entity_table[id].type;
    }
    bool defined() const
    {
        return analysis->entity_table[id].defined;
    }
    bool complete() const
    {
        return analysis->entity_table[id].details().size != 0;
    }
    uint64_t size() const
    {
        return analysis->entity_table[id].details().size;
    }
    EntityIndex member_at(uint32_t i) const
    {
        return analysis
            ->class_members[analysis->entity_table[id].first_member + i];
    }
    bool is_union() const
    {
        return analysis->entity_table[id].union_;
    }
    bool is_dynamic() const
    {
        return analysis->entity_table[id].details().dynamic;
    }
    bool has_virtual_bases() const
    {
        return analysis->entity_table[id].details().virtual_base_count != 0;
    }
    uint32_t virtual_base_count() const
    {
        return analysis->entity_table[id].details().virtual_base_count;
    }
    bool is_aggregate() const
    {
        return analysis->is_aggregate(id);
    }
    BaseRun bases() const
    {
        return analysis->bases_of(id);
    }
    BaseRun virtual_bases() const
    {
        const EntityDetails &d = analysis->entity_table[id].details();
        return {analysis->class_virtual_bases, d.first_virtual_base,
                d.first_virtual_base + d.virtual_base_count};
    }
    MemberRun members() const
    {
        return analysis->members_of(id);
    }
    ConstructorChain constructors() const
    {
        return analysis->constructors_of(analysis->entity_table[id]);
    }
    EntityIndex destructor() const
    {
        return analysis->entity_table[id].details().destructor;
    }
    template <typename F> void for_each_direct_subobject(F &&fn) const
    {
        analysis->for_each_direct_subobject(id, static_cast<F &&>(fn));
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    Class(const SemanticAnalysis &context, EntityIndex cls)
        : analysis(&context), id(cls)
    {
    }
    const SemanticAnalysis *analysis{};
    EntityIndex id;
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline Optional<sema::Class> SemanticAnalysis::as_class(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::ClassType)
        return {};
    return sema::Class(*this, e);
}

inline sema::Class SemanticAnalysis::class_of(EntityIndex e) const
{
    return sema::Class(*this, e);
}

inline Optional<sema::Class> SemanticAnalysis::as_class(QualifiedType t) const
{
    if (!t.bits)
        return {};
    const Type &r = type_table[t.unqualified()];
    if (r.kind != Type::Kind::ClassType)
        return {};
    return as_class(r.entity);
}

} // namespace cplusplus

#endif
