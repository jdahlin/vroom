/*
 * sema/class.h: classes in semantic analysis ([class]): Class, one class.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_H

#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/field.h"
#include "frontend/cplusplus/sema/function.h"

namespace cplusplus::sema
{

inline bool Class::complete(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return size(analysis) != 0;
}
inline bool Class::complete() const
{
    return complete(current_analysis());
}
inline uint64_t Class::size(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return entity(analysis).details().size;
}
inline uint64_t Class::size() const
{
    return size(current_analysis());
}
inline bool Class::is_union(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return entity(analysis).union_;
}
inline bool Class::is_union() const
{
    return is_union(current_analysis());
}
inline bool Class::dynamic(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return entity(analysis).details().dynamic;
}
inline bool Class::dynamic() const
{
    return dynamic(current_analysis());
}
inline bool Class::is_anonymous(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return static_cast<bool>(
        analysis.entity_table[id].details().anonymous_object);
}
inline bool Class::is_anonymous() const
{
    return is_anonymous(current_analysis());
}

inline bool Class::destructor_is_deleted(const SemanticAnalysis &analysis) const
{
    return destructor(analysis) &&
           analysis.entity_table[destructor(analysis)].deleted;
}

inline bool
Class::destructor_is_user_provided(const SemanticAnalysis &analysis) const
{
    return destructor(analysis) &&
           !analysis.entity_table[destructor(analysis)].implicit;
}

inline bool Class::has_virtual_bases(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return entity(analysis).details().virtual_base_count != 0;
}
inline bool Class::has_virtual_bases() const
{
    return has_virtual_bases(current_analysis());
}
inline bool Class::aggregate(const SemanticAnalysis &analysis) const
{
    return analysis.is_aggregate(*this);
}
inline Optional<Function>
Class::destructor(const SemanticAnalysis &analysis) const
{
    return analysis.function_or_none(entity(analysis).details().destructor);
}
inline Function ConstructorSteps::value(const Source &s, Position at)
{
    return {sema::indexed, at};
}
inline EntityIndex ConstructorSteps::step(const Source &s, Position at)
{
    return s.entity_table[at].details().next_constructor;
}
inline Constructors Class::constructors(const SemanticAnalysis &analysis) const
{
    return {analysis, entity(analysis).details().first_constructor,
            EntityIndex{}};
}
inline const Entity &Base::entity(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return analysis.entity_table[id];
}
inline Class Base::cls(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    return analysis.base_class_of(id);
}
inline Class Base::cls() const
{
    return cls(current_analysis());
}
inline bool Base::is_virtual(const SemanticAnalysis &analysis) const
{
    return entity(analysis).virtual_base;
}
inline bool Base::is_virtual() const
{
    return is_virtual(current_analysis());
}
inline bool Base::dependent(const SemanticAnalysis &analysis) const
{
    return entity(analysis).dependent_base;
}
inline bool Base::dependent() const
{
    return dependent(current_analysis());
}
inline Access Base::access(const SemanticAnalysis &analysis) const
{
    return entity(analysis).access;
}
inline Access Base::access() const
{
    return access(current_analysis());
}
inline QualifiedType Base::type(const SemanticAnalysis &analysis) const
{
    return entity(analysis).type;
}
inline QualifiedType Base::type() const
{
    return type(current_analysis());
}
inline Base BaseSteps::value(const Source &s, Position p)
{
    return {sema::indexed, s.class_bases[p]};
}
inline Base VirtualBaseSteps::value(const Source &s, Position p)
{
    return {sema::indexed, s.class_virtual_bases[p]};
}
inline Bases Class::bases(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    const EntityDetails &d = entity(analysis).details();
    return {analysis, d.first_base, d.first_base + d.base_count};
}
inline VirtualBases Class::virtual_bases(const SemanticAnalysis &analysis) const
{
    VCHECK(&analysis == &current_analysis());
    const EntityDetails &d = entity(analysis).details();
    return {analysis, d.first_virtual_base,
            d.first_virtual_base + d.virtual_base_count};
}
inline Entity::Linkage
Class::linkage_of_name(const SemanticAnalysis &analysis) const
{
    return entity(analysis).linkage_of_name;
}
inline bool Class::instantiated(const SemanticAnalysis &analysis) const
{
    return static_cast<bool>(entity(analysis).instantiation);
}
inline bool Class::is_lambda(const SemanticAnalysis &analysis) const
{
    return static_cast<bool>(entity(analysis).details().lambda);
}
inline Optional<const DynamicClass &>
Class::dynamic_record(const SemanticAnalysis &analysis) const
{
    return analysis.dynamic_of(id);
}
inline Field MemberSteps::value(const Source &s, Position p)
{
    return s.field_of(s.class_members[p]);
}
inline MemberRun Class::members(const SemanticAnalysis &analysis) const
{
    return analysis.members_of(entity(analysis));
}

inline Field DataMemberSteps::value(const Source &s, Position p)
{
    return {sema::indexed, s.class_members[p.at]};
}
inline FilteredPosition DataMemberSteps::first_from(const Source &s, Position p)
{
    while (p.at < p.end && s.entity_table[value(s, p)].base_subobject)
        p.at++;
    return p;
}
inline DataMembers Class::data_members(const SemanticAnalysis &analysis) const
{
    const Entity &x = entity(analysis);
    uint32_t end = x.first_member + x.member_count;
    return {analysis,
            DataMemberSteps::first_from(analysis,
                                        {.at = x.first_member, .end = end}),
            {.at = end, .end = end}};
}

inline EntityIndex BaseClassSteps::class_at(const Source &s, Position p)
{
    if (p.virtual_bases)
        return s.base_class_of(s.class_virtual_bases[p.at]);
    return s.base_class_of(s.class_bases[p.at]);
}
inline Class BaseClassSteps::value(const Source &s, Position p)
{
    return {indexed, class_at(s, p)};
}
inline BaseClassSteps::Position BaseClassSteps::first_from(const Source &s,
                                                           Position p)
{
    while (p.at < p.end && !s.is_class_entity(class_at(s, p)))
        p.at++;
    return p;
}
inline BaseClasses Class::base_classes(const SemanticAnalysis &analysis) const
{
    const EntityDetails &d = entity(analysis).details();
    uint32_t end = d.first_base + d.base_count;
    return {analysis,
            BaseClassSteps::first_from(
                analysis, {{.at = d.first_base, .end = end}, false}),
            {{.at = end, .end = end}, false}};
}
inline BaseClasses
Class::virtual_base_classes(const SemanticAnalysis &analysis) const
{
    const EntityDetails &d = entity(analysis).details();
    uint32_t end = d.first_virtual_base + d.virtual_base_count;
    return {analysis,
            BaseClassSteps::first_from(
                analysis, {{.at = d.first_virtual_base, .end = end}, true}),
            {{.at = end, .end = end}, true}};
}

inline Field SubobjectSteps::value(const Source &s, Position p)
{
    return s.field_of(entity_at(s, p));
}
inline EntityIndex SubobjectSteps::entity_at(const Source &s, Position p)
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
        const Entity &m = s.entity_table[entity_at(s, p)];
        if (!m.base_subobject && (!m.bit_field || m.name))
            break;
    }
    return p;
}
inline DirectSubobjects
Class::direct_subobjects(const SemanticAnalysis &analysis) const
{
    const Entity &x = entity(analysis);
    uint32_t bases = x.details().base_count;
    return {analysis,
            SubobjectSteps::first_from(analysis,
                                       {.c = id, .at = 0, .bases = bases}),
            {.c = id, .at = bases + x.member_count, .bases = bases}};
}

} // namespace cplusplus::sema

namespace cplusplus
{

inline ConstructorChain SemanticAnalysis::constructors_of(const Entity &x) const
{
    return {*this, x.details().first_constructor, EntityIndex{}};
}
inline ConstructorChain SemanticAnalysis::constructors_of(sema::Class c) const
{
    return constructors_of(entity_table[c]);
}
inline MemberRun SemanticAnalysis::members_of(const Entity &x) const
{
    return {*this, x.first_member, x.first_member + x.member_count};
}
inline MemberRun SemanticAnalysis::members_of(sema::Class c) const
{
    return members_of(entity_table[c]);
}

inline Optional<sema::Class> SemanticAnalysis::as_class(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::ClassType)
        return {};
    return sema::Class(sema::indexed, e);
}

inline sema::Class SemanticAnalysis::class_of(EntityIndex e) const
{
    /* (a class given up after an error has kind None, and whoever was
       working on it goes on) */
    VCHECK(e && (entity_table[e].kind == Entity::Kind::ClassType ||
                 entity_table[e].kind == Entity::Kind::None));
    return {sema::indexed, e};
}

inline Optional<sema::Class>
SemanticAnalysis::class_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return class_of(e);
}

inline sema::Scope SemanticAnalysis::scope_of(Optional<sema::Class> c) const
{
    if (!c)
        return global_scope();
    return c.value().scope(*this);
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

inline bool sema::Class::declared(const SemanticAnalysis &analysis) const
{
    return analysis.entity_table[index()].kind == Entity::Kind::ClassType;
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

namespace cplusplus::sema
{

/* a class new_class has just made */
class ClassDeclaration : public Declaring<Class>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline Scope Class::scope(const SemanticAnalysis &analysis) const
{
    return analysis.scope_at(id);
}
inline Class::operator Scope() const
{
    return {sema::indexed, id};
}

} // namespace cplusplus::sema

namespace cplusplus
{

inline sema::ClassDeclaration SemanticAnalysis::new_class(uint32_t name,
                                                          sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::ClassType, name, scope)};
}

} // namespace cplusplus

#endif
