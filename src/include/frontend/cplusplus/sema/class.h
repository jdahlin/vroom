/*
 * sema/class.h: classes in semantic analysis ([class]): Class, one class.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

/* the stepping rules of Class::direct_subobjects */
struct SubobjectSteps {
    using Source = SemanticAnalysis;
    struct Position {
        EntityIndex c;
        /* among the bases, then (from bases on) among the members */
        uint32_t at = 0, bases = 0;
        bool operator==(const Position &other) const
        {
            return at == other.at;
        }
    };
    static EntityIndex value(const Source &s, Position p);
    static Position step(const Source &s, Position p)
    {
        p.at++;
        return first_from(s, p);
    }
    /* p, or the next position that is no repeated base or unnamed
       bit-field */
    static Position first_from(const Source &s, Position p);
};
using DirectSubobjects = EntityRange<SubobjectSteps>;

/*
 * [class]: one class, as the analysis sees it: a checked handle of the
 * context and the entity (small, passed by value; records store the
 * EntityIndex).  Only SemanticAnalysis::as_class and class_of make one, and
 * both check the entity's kind, so a function taking a Class checks nothing.
 * It is for walking a class or asking several things of it; a single field
 * is read from the entity.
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
    /* [intro.object]/2: the direct base class subobjects, then the
       non-static data members, in declaration order.  A base with storage
       is among the members too and comes once; an unnamed bit-field is no
       member ([class.bit]/2). */
    DirectSubobjects direct_subobjects() const
    {
        const Entity &x = analysis->entity_table[id];
        uint32_t bases = x.details().base_count;
        return {*analysis,
                SubobjectSteps::first_from(*analysis, {id, 0, bases}),
                {id, bases + x.member_count, bases}};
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

inline EntityIndex sema::SubobjectSteps::value(const Source &s, Position p)
{
    const Entity &x = s.entity_table[p.c];
    if (p.at < p.bases)
        return s.class_bases[x.details().first_base + p.at];
    return s.class_members[x.first_member + p.at - p.bases];
}

inline sema::SubobjectSteps::Position
sema::SubobjectSteps::first_from(const Source &s, Position p)
{
    uint32_t end = p.bases + s.entity_table[p.c].member_count;
    for (; p.at >= p.bases && p.at < end; p.at++) {
        const Entity &m = s.entity_table[value(s, p)];
        if (!m.base_subobject && (!m.bit_field || m.name))
            break;
    }
    return p;
}

inline Optional<sema::Class> SemanticAnalysis::as_class(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::ClassType)
        return {};
    return sema::Class(*this, e);
}

inline sema::Class SemanticAnalysis::class_of(EntityIndex e) const
{
    VCHECK(e && entity_table[e].kind == Entity::Kind::ClassType);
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
