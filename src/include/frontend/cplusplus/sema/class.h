/*
 * sema/class.h: classes in semantic analysis ([class]): Class, one class.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

class Class;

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
/* a part of a table, some of whose entries are passed over */
struct FilteredPosition {
    uint32_t at = 0, end = 0;
    bool operator==(const FilteredPosition &other) const
    {
        return at == other.at;
    }
};
/* those of Class::data_members: class_members but the base subobjects */
struct DataMemberSteps {
    using Source = SemanticAnalysis;
    using Position = FilteredPosition;
    static EntityIndex value(const Source &s, Position p);
    static Position step(const Source &s, Position p)
    {
        return first_from(s, {p.at + 1, p.end});
    }
    static Position first_from(const Source &s, Position p);
};
/* those of Class::base_classes and virtual_base_classes: the class of each
   base-specifier that names one (an erroneous one may not) */
struct BaseClassSteps {
    using Source = SemanticAnalysis;
    struct Position : FilteredPosition {
        bool virtual_bases = false;
    };
    static Class value(const Source &s, Position p);
    static Position step(const Source &s, Position p)
    {
        p.at++;
        return first_from(s, p);
    }
    static Position first_from(const Source &s, Position p);
    static EntityIndex class_at(const Source &s, Position p);
};
using DirectSubobjects = EntityRange<SubobjectSteps>;
using DataMembers = EntityRange<DataMemberSteps>;
using BaseClasses = EntityRange<BaseClassSteps>;

/*
 * [class]: one class, as the analysis sees it: a checked handle of the
 * context and the entity (small, passed by value; records store the
 * EntityIndex).  It answers what class code asks of a class and walks its
 * bases and members, so that code filters no class_members and unwraps no
 * base-specifier.  Only SemanticAnalysis::as_class and class_of make one, and
 * both check the entity's kind, so a function taking a Class checks nothing.
 */
class Class
{
  public:
    Class() = default;
    EntityIndex index() const
    {
        return id;
    }
    /* a class is an entity wherever one is taken (the way back is
       class_of, which checks) */
    operator EntityIndex() const
    {
        return id;
    }
    friend bool operator==(Class a, Class b)
    {
        return a.id == b.id;
    }
    /* the entity's own facts (inline below) */
    /* false for one given up after an error */
    bool declared() const;
    bool defined() const;
    /* [class.mem]/6: defined, with its size known */
    bool complete() const;
    uint64_t size() const;
    bool is_union() const;
    /* [abi:definitions] dynamic class: it has a virtual function or a
       virtual base, so a virtual table pointer */
    bool dynamic() const;
    bool has_virtual_bases() const;
    bool aggregate() const;
    /* none while it has none declared, implicitly or not */
    EntityIndex destructor() const;
    ConstructorChain constructors() const;

    /* [class.prop]/2: no non-static data member but bit-fields of size zero,
       no virtual function or base, every base empty; not a union */
    bool empty() const;
    /* [class.virtual]/1: it declares or inherits a virtual function (a
       virtual base alone does not make it so) */
    bool polymorphic() const;
    /* [class.dtor]/9: its destructor, or that of a base, is virtual */
    bool has_virtual_destructor() const;
    /* [class.derived]/2: whether base is a direct or indirect base class of
       it, virtual ones included */
    bool derives_from(Class base) const;

    /* its non-static data members in declaration order, without the base
       subobjects class_members lists among them; with the unnamed
       bit-fields, which have a place in it but are no members
       ([class.bit]/2) */
    DataMembers data_members() const;
    /* its direct base classes, virtual ones too, in the order written */
    BaseClasses base_classes() const;
    /* [class.mi]/4: every virtual base class, direct or not, once */
    BaseClasses virtual_base_classes() const;
    /* the base class subobjects themselves: their access, offset and whether
       they are virtual */
    BaseRun bases() const;
    BaseRun virtual_bases() const;
    /* [intro.object]/2: the direct base class subobjects, then the
       non-static data members, in declaration order.  A base with storage
       is among the members too and comes once; an unnamed bit-field is no
       member ([class.bit]/2). */
    DirectSubobjects direct_subobjects() const;
    /* everything laid out in it: the non-static data members and, where they
       are, the base subobjects with storage */
    MemberRun members() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend struct BaseClassSteps;
    Class(const SemanticAnalysis &context, EntityIndex cls)
        : analysis(&context), id(cls)
    {
    }
    const Entity &entity() const;
    const SemanticAnalysis *analysis{};
    EntityIndex id;
};

inline const Entity &Class::entity() const
{
    return analysis->entity_table[id];
}
inline bool Class::defined() const
{
    return entity().defined;
}
inline bool Class::complete() const
{
    return size() != 0;
}
inline uint64_t Class::size() const
{
    return entity().details().size;
}
inline bool Class::is_union() const
{
    return entity().union_;
}
inline bool Class::dynamic() const
{
    return entity().details().dynamic;
}
inline bool Class::has_virtual_bases() const
{
    return entity().details().virtual_base_count != 0;
}
inline bool Class::aggregate() const
{
    return analysis->is_aggregate(*this);
}
inline EntityIndex Class::destructor() const
{
    return entity().details().destructor;
}
inline ConstructorChain Class::constructors() const
{
    return analysis->constructors_of(entity());
}
inline BaseRun Class::bases() const
{
    return analysis->bases_of(entity());
}
inline BaseRun Class::virtual_bases() const
{
    const EntityDetails &d = entity().details();
    return {analysis->class_virtual_bases, d.first_virtual_base,
            d.first_virtual_base + d.virtual_base_count};
}
inline MemberRun Class::members() const
{
    return analysis->members_of(entity());
}

inline EntityIndex DataMemberSteps::value(const Source &s, Position p)
{
    return s.class_members[p.at];
}
inline FilteredPosition DataMemberSteps::first_from(const Source &s, Position p)
{
    while (p.at < p.end && s.entity_table[value(s, p)].base_subobject)
        p.at++;
    return p;
}
inline DataMembers Class::data_members() const
{
    const Entity &x = entity();
    uint32_t end = x.first_member + x.member_count;
    return {*analysis,
            DataMemberSteps::first_from(*analysis, {x.first_member, end}),
            {end, end}};
}

inline EntityIndex BaseClassSteps::class_at(const Source &s, Position p)
{
    if (p.virtual_bases)
        return s.base_class_of(s.class_virtual_bases[p.at]);
    return s.base_class_of(s.class_bases[p.at]);
}
inline Class BaseClassSteps::value(const Source &s, Position p)
{
    return {s, class_at(s, p)};
}
inline BaseClassSteps::Position BaseClassSteps::first_from(const Source &s,
                                                           Position p)
{
    while (p.at < p.end && !s.is_class_entity(class_at(s, p)))
        p.at++;
    return p;
}
inline BaseClasses Class::base_classes() const
{
    const EntityDetails &d = entity().details();
    uint32_t end = d.first_base + d.base_count;
    return {*analysis,
            BaseClassSteps::first_from(*analysis, {{d.first_base, end}, false}),
            {{end, end}, false}};
}
inline BaseClasses Class::virtual_base_classes() const
{
    const EntityDetails &d = entity().details();
    uint32_t end = d.first_virtual_base + d.virtual_base_count;
    return {*analysis,
            BaseClassSteps::first_from(*analysis,
                                       {{d.first_virtual_base, end}, true}),
            {{end, end}, true}};
}

inline EntityIndex SubobjectSteps::value(const Source &s, Position p)
{
    const Entity &x = s.entity_table[p.c];
    if (p.at < p.bases)
        return s.class_bases[x.details().first_base + p.at];
    return s.class_members[x.first_member + p.at - p.bases];
}
inline SubobjectSteps::Position SubobjectSteps::first_from(const Source &s,
                                                           Position p)
{
    uint32_t end = p.bases + s.entity_table[p.c].member_count;
    for (; p.at >= p.bases && p.at < end; p.at++) {
        const Entity &m = s.entity_table[value(s, p)];
        if (!m.base_subobject && (!m.bit_field || m.name))
            break;
    }
    return p;
}
inline DirectSubobjects Class::direct_subobjects() const
{
    const Entity &x = entity();
    uint32_t bases = x.details().base_count;
    return {*analysis,
            SubobjectSteps::first_from(*analysis, {id, 0, bases}),
            {id, bases + x.member_count, bases}};
}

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
    /* (a class given up after an error has kind None, and whoever was
       working on it goes on) */
    VCHECK(e && (entity_table[e].kind == Entity::Kind::ClassType ||
                 entity_table[e].kind == Entity::Kind::None));
    return sema::Class(*this, e);
}

inline Optional<sema::Class>
SemanticAnalysis::class_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return class_of(e);
}

inline EntityIndex SemanticAnalysis::entity_of(Optional<sema::Class> c)
{
    if (!c)
        return {};
    return c.value();
}

inline sema::Class SemanticAnalysis::base_class_of(EntityIndex base_spec) const
{
    return class_of(
        type_table[entity_table[base_spec].type.unqualified()].entity);
}

inline Optional<sema::Class>
SemanticAnalysis::element_class(QualifiedType t) const
{
    const struct Type &r = type_table[element_type(t).unqualified()];
    if (r.kind != Type::Kind::ClassType)
        return {};
    return class_or_none(r.entity);
}

inline Optional<sema::Class> SemanticAnalysis::access_enclosing_class() const
{
    if (unrelated_access_context)
        return {};
    return current_class();
}

inline bool sema::Class::declared() const
{
    return analysis->entity_table[index()].kind == Entity::Kind::ClassType;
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
