/*
 * sema/declared.h: the inline definitions of sema/declared-type.h and of the
 * ways the analysis makes its handles.  Included by sema.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

inline const Entity &Declared::entity() const
{
    return analysis->entity_table[id];
}
inline uint32_t Declared::name() const
{
    return entity().name;
}
inline Scope Declared::enclosing() const
{
    return analysis->scope_at(entity().enclosing);
}
inline Scope Scope::parent() const
{
    if (global())
        return *this;
    return enclosing();
}
inline bool Scope::namespace_scope() const
{
    return global() || entity().kind == Entity::Kind::NamespaceEntity;
}
inline bool Scope::class_scope() const
{
    return !global() && entity().kind == Entity::Kind::ClassType;
}
inline Scope Scope::innermost_namespace() const
{
    Scope at = *this;
    while (!at.namespace_scope())
        at = at.parent();
    return at;
}
inline bool Scope::inline_namespace() const
{
    return !global() && namespace_scope() && entity().inline_;
}
inline Scope Scope::outside_inline_namespaces() const
{
    Scope at = *this;
    while (at.inline_namespace())
        at = at.parent();
    return at;
}
inline bool Scope::encloses(Scope inner) const
{
    for (;; inner = inner.parent()) {
        if (inner == *this)
            return true;
        if (inner.global())
            return false;
    }
}
inline bool Scope::within_unnamed_namespace() const
{
    for (Scope at = *this; !at.global(); at = at.parent())
        if (at.namespace_scope() && !at.name())
            return true;
    return false;
}
inline QualifiedType Declared::type() const
{
    return entity().type;
}
inline Access Declared::access() const
{
    return entity().access;
}
inline bool Declared::defined() const
{
    return entity().defined;
}
inline bool Function::member() const
{
    return enclosing().class_scope();
}
inline bool Function::nonstatic_member() const
{
    return entity().nonstatic_member;
}
inline bool Function::constructor() const
{
    return entity().special == Entity::SpecialMember::Constructor;
}
inline bool Function::destructor() const
{
    return entity().special == Entity::SpecialMember::Destructor;
}
inline bool Function::deleted() const
{
    return entity().deleted;
}
inline bool Function::defaulted() const
{
    return entity().defaulted;
}
template <typename Handle> inline Entity &Declaring<Handle>::record() const
{
    return writer->entity_table[this->id];
}
template <typename Handle>
inline void Declaring<Handle>::declare_type(QualifiedType declared) const
{
    this->record().type = declared;
}
template <typename Handle>
inline void Declaring<Handle>::declare_access(Access declared) const
{
    this->record().access = declared;
}
template <typename Handle>
inline void Declaring<Handle>::declare_linkage(Entity::Linkage declared) const
{
    this->record().linkage_of_name = declared;
}
template <typename Handle> inline void Declaring<Handle>::declare_inline() const
{
    this->record().inline_ = true;
}
template <typename Handle>
inline void Declaring<Handle>::declare_constexpr(bool immediate) const
{
    this->record().constexpr_ = true;
    this->record().immediate = immediate;
}
template <typename Handle> inline void Declaring<Handle>::define() const
{
    this->record().defined = true;
}
inline void FunctionDeclaration::declare_exceptions(
    const ExceptionSpecification &declared) const
{
    record().exceptions = declared;
}
inline void
FunctionDeclaration::declare_nonstatic_member(Qualifiers cv,
                                              RefQualifier ref) const
{
    Entity &x = record();
    x.nonstatic_member = true;
    x.member_cv = cv;
    x.member_ref = ref;
}
inline void
FunctionDeclaration::declare_special_member(Entity::SpecialMember which) const
{
    record().special = which;
}
inline void
FunctionDeclaration::declare_operator(PreprocessingOpOrPunc op) const
{
    declare_operator();
    writer->entity_table.set(record(), &EntityDetails::implemented, op);
}
inline void FunctionDeclaration::declare_operator() const
{
    record().operator_function = true;
}
inline void FunctionDeclaration::declare_explicit(bool is_explicit) const
{
    record().explicit_ = is_explicit;
}
inline void FunctionDeclaration::declare_deleted(bool is_deleted) const
{
    record().deleted = is_deleted;
}
inline void FunctionDeclaration::define_implicitly() const
{
    Entity &x = record();
    x.inline_ = true;
    x.defined = true;
    x.implicit = true;
}
inline void VariableDeclaration::declare_nonstatic_member() const
{
    record().nonstatic_member = true;
}
inline void VariableDeclaration::declare_field_number(uint32_t number) const
{
    record().field = number;
}
inline void VariableDeclaration::declare_automatic() const
{
    record().automatic = true;
}
inline void ScopeDeclaration::declare_parameter_scope() const
{
    record().parameter_scope = true;
}
inline void ScopeDeclaration::declare_template_scope() const
{
    record().template_scope = true;
}
inline bool Variable::static_member() const
{
    return enclosing().class_scope();
}
inline bool Variable::parameter() const
{
    return !enclosing().global() &&
           analysis->entity_table[enclosing()].parameter_scope;
}
inline uint32_t Pack::size() const
{
    return entity().member_count;
}
inline bool Namespace::inline_namespace() const
{
    return entity().inline_;
}
inline Namespace::operator Scope() const
{
    return {*analysis, id};
}
inline Class::operator Scope() const
{
    return {*analysis, id};
}
inline bool Field::unnamed_bit_field() const
{
    return bit_field() && !name();
}
inline bool Field::no_unique_address() const
{
    return entity().no_unique_address;
}
inline bool Field::has_default_initializer() const
{
    return static_cast<bool>(entity().details().default_initializer);
}
inline bool Function::implicit() const
{
    return entity().implicit;
}
inline bool Function::constexpr_function() const
{
    return entity().constexpr_;
}
inline bool Function::explicit_function() const
{
    return entity().explicit_;
}
inline bool Field::bit_field() const
{
    return entity().bit_field;
}
inline bool Field::mutable_member() const
{
    return entity().mutable_member;
}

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
inline EntityIndex Specialization::entity() const
{
    return analysis->instantiations[id].specialization;
}
inline EntityIndex Specialization::template_entity() const
{
    return analysis->instantiations[id].template_entity;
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

#define VCC_HANDLE_OF(Name, lower, condition)                                  \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(EntityIndex e)    \
        const                                                                  \
    {                                                                          \
        if (!e)                                                                \
            return {};                                                         \
        const Entity &x = entity_table[e];                                     \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(*this, e);                                           \
    }                                                                          \
    inline sema::Name SemanticAnalysis::lower##_of(EntityIndex e) const        \
    {                                                                          \
        return as_##lower(e).value();                                          \
    }

VCC_HANDLE_OF(Function, function, x.kind == Entity::Kind::Function)
VCC_HANDLE_OF(Variable, variable,
              x.kind == Entity::Kind::Variable && !x.nonstatic_member)
VCC_HANDLE_OF(Field, field,
              x.kind == Entity::Kind::Variable && x.nonstatic_member)
VCC_HANDLE_OF(Typedef, typedef, x.kind == Entity::Kind::TypedefName)
VCC_HANDLE_OF(Namespace, namespace, x.kind == Entity::Kind::NamespaceEntity)
VCC_HANDLE_OF(Enumerator, enumerator, x.kind == Entity::Kind::Enumerator)
VCC_HANDLE_OF(StructuredBinding, structured_binding,
              x.kind == Entity::Kind::StructuredBinding)
VCC_HANDLE_OF(Pack, pack, x.kind == Entity::Kind::Pack)
VCC_HANDLE_OF(DependentMember, dependent_member,
              x.kind == Entity::Kind::DependentMember)
VCC_HANDLE_OF(TypeTransformation, type_transformation,
              x.kind == Entity::Kind::TypeTransformation)
VCC_HANDLE_OF(DependentValue, dependent_value,
              x.kind == Entity::Kind::DependentValue)
VCC_HANDLE_OF(DependentWritten, dependent_written,
              x.kind == Entity::Kind::DependentWritten)
#undef VCC_HANDLE_OF

inline sema::ClassDeclaration SemanticAnalysis::new_class(uint32_t name,
                                                          sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::ClassType, name, scope)};
}
inline sema::StructuredBindingDeclaration
SemanticAnalysis::new_structured_binding(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::StructuredBinding, name, scope)};
}
inline sema::PackDeclaration SemanticAnalysis::new_pack(uint32_t name,
                                                        sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Pack, name, scope)};
}
inline sema::EnumerationDeclaration
SemanticAnalysis::new_enumeration(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Enumeration, name, scope)};
}
inline sema::DependentValueDeclaration
SemanticAnalysis::new_dependent_value(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::DependentValue, name, scope)};
}
inline sema::DependentWrittenDeclaration
SemanticAnalysis::new_dependent_written(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::DependentWritten, name, scope)};
}
inline Optional<sema::Scope> SemanticAnalysis::as_scope(EntityIndex e) const
{
    if (!e)
        return sema::Scope(*this, e);
    switch (entity_table[e].kind) {
    case Entity::Kind::NamespaceEntity:
    case Entity::Kind::ClassType:
    case Entity::Kind::Enumeration:
    case Entity::Kind::Function:
    case Entity::Kind::BlockScope:
        return sema::Scope(*this, e);
    default:
        return {};
    }
}

inline Optional<sema::Template>
SemanticAnalysis::as_template(EntityIndex e) const
{
    if (!e || !entity_table[e].template_record)
        return {};
    return sema::Template(*this, entity_table[e].template_record);
}
inline Optional<sema::Specialization>
SemanticAnalysis::as_specialization(EntityIndex e) const
{
    if (!e || !entity_table[e].instantiation)
        return {};
    return sema::Specialization(*this, entity_table[e].instantiation);
}
inline sema::Template
SemanticAnalysis::new_template(const FunctionTemplate &record)
{
    function_templates.append(record);
    return {*this, TemplateRef::at(function_templates.size() - 1)};
}
inline sema::Specialization
SemanticAnalysis::new_specialization(const InstantiationRecord &record)
{
    instantiations.append(record);
    return {*this, InstantiationRef::at(instantiations.size() - 1)};
}

inline sema::FunctionDeclaration
SemanticAnalysis::new_function(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Function, name, scope)};
}
inline sema::VariableDeclaration
SemanticAnalysis::new_variable(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Variable, name, scope)};
}
inline sema::TypedefDeclaration SemanticAnalysis::new_typedef(uint32_t name,
                                                              sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::TypedefName, name, scope)};
}
inline sema::NamespaceDeclaration
SemanticAnalysis::new_namespace(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::NamespaceEntity, name, scope)};
}
inline sema::ScopeDeclaration
SemanticAnalysis::new_block_scope(sema::Scope outer)
{
    return {*this, entity_table.make(Entity::Kind::BlockScope, 0, outer)};
}

} // namespace cplusplus

#endif
