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

inline bool Class::complete() const
{
    return byte_size() != 0;
}
inline uint64_t Class::byte_size() const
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
inline bool Class::is_anonymous() const
{
    return static_cast<bool>(
        current_analysis().entity_table[id].details().anonymous_object);
}

inline bool Class::destructor_is_deleted() const
{
    const SemanticAnalysis &analysis = current_analysis();
    EntityIndex d = analysis.entity_table[id].details().destructor;
    return d && analysis.entity_table[d].deleted;
}

inline bool Class::destructor_is_user_provided() const
{
    const SemanticAnalysis &analysis = current_analysis();
    EntityIndex d = analysis.entity_table[id].details().destructor;
    return d && !analysis.entity_table[d].implicit;
}

inline bool Class::has_virtual_bases() const
{
    return entity().details().virtual_base_count != 0;
}
inline bool Class::aggregate() const
{
    return current_analysis().is_aggregate(*this);
}
inline Optional<Function> Class::destructor() const
{
    const SemanticAnalysis &analysis = current_analysis();
    return analysis.function_or_none(
        analysis.entity_table[id].details().destructor);
}
inline Function ConstructorSteps::value(const Source &s, Position at)
{
    return {sema::indexed, at};
}
inline EntityIndex ConstructorSteps::step(const Source &s, Position at)
{
    return s.entity_table[at].details().next_constructor;
}
inline Constructors Class::constructors() const
{
    const SemanticAnalysis &analysis = current_analysis();
    return {analysis, analysis.entity_table[id].details().first_constructor,
            EntityIndex{}};
}
inline const Entity &Base::entity() const
{
    return current_analysis().entity_table[id];
}
inline Class Base::cls() const
{
    return current_analysis().base_class_of(id);
}
inline bool Base::is_virtual() const
{
    return entity().virtual_base;
}
inline bool Base::dependent() const
{
    return entity().dependent_base;
}
inline Access Base::access() const
{
    return entity().access;
}
inline QualifiedType Base::type() const
{
    return entity().type;
}
inline Base BaseSteps::value(const Source &s, Position p)
{
    return s.class_bases[p];
}
inline Base VirtualBaseSteps::value(const Source &s, Position p)
{
    return {sema::indexed, s.class_virtual_bases[p]};
}
inline Bases Class::bases() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const EntityDetails &d = analysis.entity_table[id].details();
    return {analysis, d.first_base, d.first_base + d.base_count};
}
inline VirtualBases Class::virtual_bases() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const EntityDetails &d = analysis.entity_table[id].details();
    return {analysis, d.first_virtual_base,
            d.first_virtual_base + d.virtual_base_count};
}
inline Entity::Linkage Class::linkage_of_name() const
{
    return entity().linkage_of_name;
}
inline bool Class::instantiated() const
{
    return static_cast<bool>(entity().instantiation);
}
inline bool Class::is_lambda() const
{
    return static_cast<bool>(entity().details().lambda);
}
inline Optional<const DynamicClass &> Class::dynamic_record() const
{
    return current_analysis().dynamic_of(*this);
}
inline Field MemberSteps::value(const Source &s, Position p)
{
    return s.field_of(s.class_members[p]);
}
inline MemberRun Class::members() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const Entity &x = analysis.entity_table[id];
    return {analysis, x.first_member, x.first_member + x.member_count};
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
inline DataMembers Class::data_members() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const Entity &x = analysis.entity_table[id];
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
inline BaseClasses Class::base_classes() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const EntityDetails &d = analysis.entity_table[id].details();
    uint32_t end = d.first_base + d.base_count;
    return {analysis,
            BaseClassSteps::first_from(
                analysis, {{.at = d.first_base, .end = end}, false}),
            {{.at = end, .end = end}, false}};
}
inline BaseClasses Class::virtual_base_classes() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const EntityDetails &d = analysis.entity_table[id].details();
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
inline DirectSubobjects Class::direct_subobjects() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const Entity &x = analysis.entity_table[id];
    uint32_t bases = x.details().base_count;
    return {analysis,
            SubobjectSteps::first_from(analysis,
                                       {.c = id, .at = 0, .bases = bases}),
            {.c = id, .at = bases + x.member_count, .bases = bases}};
}

} // namespace cplusplus::sema

namespace cplusplus
{
inline sema::Declared SemanticNode::declared_a() const
{
    return sema::current_analysis().declared_of(entity_a());
}
inline sema::Declared SemanticNode::declared_b() const
{
    return sema::current_analysis().declared_of(entity_b());
}
inline sema::Variable SemanticNode::variable_a() const
{
    return sema::current_analysis().variable_of(entity_a());
}
inline sema::Function SemanticNode::function_a() const
{
    return sema::current_analysis().function_of(entity_a());
}
inline sema::Function SemanticNode::function_b() const
{
    return sema::current_analysis().function_of(entity_b());
}
inline sema::Class SemanticNode::class_a() const
{
    return sema::current_analysis().class_of(entity_a());
}
inline sema::Class SemanticNode::class_b() const
{
    return sema::current_analysis().class_of(entity_b());
}
inline sema::Field SemanticNode::field_a() const
{
    return sema::current_analysis().field_of(entity_a());
}
inline sema::Field SemanticNode::field_b() const
{
    return sema::current_analysis().field_of(entity_b());
}
inline Optional<sema::Field> SemanticNode::field_or_none_a() const
{
    return sema::current_analysis().field_or_none(entity_a());
}
inline Optional<sema::Field> SemanticNode::field_or_none_b() const
{
    return sema::current_analysis().field_or_none(entity_b());
}
inline Optional<sema::Declared> SemanticNode::declared_or_none_a() const
{
    return sema::current_analysis().declared_or_none(entity_a());
}
inline Optional<sema::Declared> SemanticNode::declared_or_none_b() const
{
    return sema::current_analysis().declared_or_none(entity_b());
}
inline Optional<sema::Function> SemanticNode::function_or_none_a() const
{
    return sema::current_analysis().function_or_none(entity_a());
}
inline Optional<sema::Function> SemanticNode::function_or_none_b() const
{
    return sema::current_analysis().function_or_none(entity_b());
}
inline Optional<sema::Variable> SemanticNode::variable_or_none_a() const
{
    return sema::current_analysis().variable_or_none(entity_a());
}

inline sema::Declared OverloadSteps::value(const Source &, Position at)
{
    return sema::current_analysis().declared_of(at);
}

inline ConstructorChain SemanticAnalysis::constructors_of(const Entity &x) const
{
    return {*this, x.details().first_constructor, EntityIndex{}};
}
inline ConstructorChain SemanticAnalysis::constructors_of(sema::Class c) const
{
    return constructors_of(entity_table[c]);
}

inline ConstructorChain
SemanticAnalysis::uncalled_constructors_of(sema::Class c) const
{
    return {*this, entity_table[c].details().first_uncalled_constructor,
            EntityIndex{}};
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
    return c.value().scope();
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

inline sema::Class sema::Declared::to_class() const
{
    return current_analysis().class_of(index());
}
inline Optional<sema::Class> sema::Declared::as_class() const
{
    return current_analysis().as_class(index());
}
inline sema::Declared sema::Scope::declared() const
{
    return current_analysis().declared_of(index());
}
inline sema::Class sema::Scope::to_class() const
{
    return current_analysis().class_of(index());
}
inline Optional<sema::Class> sema::Scope::as_class() const
{
    return current_analysis().as_class(index());
}

inline bool sema::Class::declared() const
{
    return current_analysis().entity_table[index()].kind ==
           Entity::Kind::ClassType;
}

inline Optional<sema::Class> sema::Class::if_declared() const
{
    if (!declared())
        return {};
    return *this;
}

inline sema::Class SemanticAnalysis::class_of(QualifiedType t) const
{
    return class_of(type_table[t.unqualified()].entity);
}

inline Optional<sema::Class>
SemanticAnalysis::class_or_none(QualifiedType t) const
{
    return class_or_none(type_table[t.unqualified()].entity);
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

inline Scope Class::scope() const
{
    return current_analysis().scope_at(id);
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
