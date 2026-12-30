/*
 * model-inline.h: the handles' accessors that a unit calls most, each a read
 * of a record or a test of a kind, in line (doc/PLAN-sema.md, "Accessors in
 * line"); the rest are in model.cpp.  storage.h includes it at its end, as
 * model/ does not know the storage: a file that calls one of these includes
 * storage.h or context.h.
 */
#pragma once

#include "storage.h"

namespace cplusplus::sema
{

/* an entity's own record, read: each model entity reads its record
   through record(), and only here (its mutations: mutable_record, in
   context/) */
inline const auto &Function::record() const
{
    return home->functions[home->declarations[slot].detail.function_record()];
}

/* ... what few functions have: its record of those, or one with nothing
   set */
inline const Storage::RareFunctionRecord no_rare_function{};
inline const auto &Function::rare() const
{
    if (auto index = record().rare)
        return home->rare_functions[*index];
    return no_rare_function;
}

inline const auto &Class::record() const
{
    return home->classes[home->declarations[slot].detail.class_record()];
}

inline const auto &Variable::record() const
{
    return home->variables[home->declarations[slot].detail.variable_record()];
}

/* a variable-like declaration's record (a type alias's, a template
   parameter's: no handle of their own) */
inline const Storage::VariableRecord &
variable_record(const Storage &storage, DeclarationIndex declaration)
{
    return storage
        .variables[storage.declarations[declaration].detail.variable_record()];
}

/* the declaration a name in a scope stands for: a using-declaration's,
   its target's */
inline DeclarationIndex through_using(const Storage &storage,
                                      DeclarationIndex at)
{
    const DeclarationDetail &detail = storage.declarations[at].detail;
    if (detail.kind() == DeclarationKind::Using)
        return detail.using_target();
    return at;
}

/* `at`, or the first after it of its name that a member function of the
   class does not hide ([namespace.udecl]/14) and that the module unit
   analysed sees ([basic.scope.namespace]/2) */
inline Optional<DeclarationIndex> visible(const Storage &storage,
                                          Optional<DeclarationIndex> at)
{
    while (at && (storage.declarations[*at].hidden ||
                  (storage.module_units.filters &&
                   !storage.seen_from(storage.module_units.current(), *at))))
        at = storage.declarations[*at].same_name;
    return at;
}

inline const Storage::TemplateRecord &
template_record(const Storage &storage, DeclarationIndex declaration)
{
    return storage
        .templates[storage.declarations[declaration].detail.template_record()];
}

inline Type Expression::type() const
{
    return Type::bound(*home, home->expressions[slot].type);
}

inline ValueCategory Expression::category() const
{
    return home->expressions[slot].category;
}

inline ExpressionKind Expression::kind() const
{
    return home->expressions[slot].kind;
}

inline DependentForm Expression::dependent_form() const
{
    return home->expressions[slot].of(ExpressionKind::Dependent).dependent.form;
}

inline Location Expression::where() const
{
    return home->expressions[slot].where;
}

inline DeclarationKind Declaration::kind() const
{
    return home->declarations[slot].detail.kind();
}

inline Name Declaration::name() const
{
    return home->declarations[slot].name;
}

inline Optional<Function> Declaration::as_function() const
{
    if (kind() != DeclarationKind::Function)
        return none_value;
    return Function(*home, slot);
}

inline Scope Declaration::scope() const
{
    return {*home, home->declarations[slot].scope};
}

inline Optional<Variable> Declaration::as_variable() const
{
    if (kind() != DeclarationKind::Variable)
        return none_value;
    return Variable(*home, slot);
}

inline ParameterList Function::parameters() const
{
    return {*home, record().parameters};
}

inline Optional<Satisfaction> Function::satisfied() const
{
    return rare().satisfied;
}

inline bool Scope::has_inline_namespaces() const
{
    return static_cast<bool>(home->scopes[slot].inline_namespaces);
}

inline Optional<Namespace> Scope::first_inline_namespace() const
{
    return handle<Namespace>(*home, home->scopes[slot].inline_namespaces);
}

inline Optional<Namespace> Namespace::next_inline() const
{
    return handle<Namespace>(
        *home,
        home->namespaces[home->declarations[slot].detail.namespace_record()]
            .next_inline);
}

inline Optional<UsingDirectiveIndex> Scope::first_directive() const
{
    return home->scopes[slot].directives;
}

inline uint16_t Scope::template_levels() const
{
    return home->scopes[slot].template_levels;
}

inline bool Scope::is_template_parameters() const
{
    return kind() == ScopeKind::TemplateParameters;
}

inline bool Scope::renames_parameters() const
{
    return home->scopes[slot].renames_parameters;
}

inline ScopeKind Scope::kind() const
{
    return home->scopes[slot].kind;
}

inline Optional<Scope> Scope::enclosing() const
{
    return handle<Scope>(*home, home->scopes[slot].enclosing);
}

inline Scope Scope::past_blocks_without(Name name) const
{
    const uint32_t bit = name.bit();
    ScopeIndex at = slot;
    for (;;) {
        const Storage::ScopeRecord &here = home->scopes[at];
        if ((here.kind != ScopeKind::Block &&
             here.kind != ScopeKind::FunctionParameters) ||
            (here.names_present & bit) || here.directives || !here.enclosing)
            return {*home, at};
        at = *here.enclosing;
    }
}

inline bool Scope::is_in_blocks_of(Scope outer) const
{
    for (ScopeIndex at = slot; !(at == outer.slot);) {
        const Storage::ScopeRecord &here = home->scopes[at];
        if ((here.kind != ScopeKind::Block &&
             here.kind != ScopeKind::FunctionParameters) ||
            !here.enclosing)
            return false;
        at = *here.enclosing;
    }
    return true;
}

inline Optional<Declaration> Scope::owner() const
{
    return handle<Declaration>(*home, home->scopes[slot].owner);
}

inline Optional<Declaration> Scope::introduction(Name name) const
{
    return handle<Declaration>(*home,
                               visible(*home, home->names_first(slot, name)));
}

inline Declaration LookupEntry::target() const
{
    return {*home, through_using(*home, at)};
}

inline Optional<Declaration> LookupResult::first() const
{
    if (!found)
        return none_value;
    return LookupEntry(*found).target();
}

inline Optional<Declaration> Scope::find(Name name) const
{
    auto found = visible(*home, home->names_first(slot, name));
    if (!found)
        return none_value;
    return Declaration(*home, through_using(*home, *found));
}

inline Scope::Members Scope::begin() const
{
    return {home, home->scopes[slot].first};
}

inline LookupResult::Iterator LookupResult::begin() const
{
    if (!found)
        return end();
    return {found->record_storage(), found->index(), bound, others, several};
}

inline Declaration LookupResult::Iterator::operator*() const
{
    return {*home, through_using(*home, *at)};
}

inline Optional<Class> LookupResult::naming() const
{
    if (!naming_)
        return none_value;
    return naming_->as_class();
}

inline Scope::Members &Scope::Members::operator++()
{
    at = home->declarations[*at].next;
    return *this;
}

inline Scope Namespace::members() const
{
    return {*home,
            home->namespaces[home->declarations[slot].detail.namespace_record()]
                .members};
}

inline Optional<Template> Declaration::as_template() const
{
    if (kind() != DeclarationKind::Template)
        return none_value;
    return Template(*home, slot);
}

inline DeclarationKind Template::templated() const
{
    return template_record(*home, slot).templated;
}

inline Optional<TemplateParameterPosition> Template::parameter_position() const
{
    const Storage::TemplateRecord &t = template_record(*home, slot);
    if (!t.is_parameter)
        return none_value;
    return TemplateParameterPosition::unpacked(t.position);
}

inline uint32_t Template::parameter_count() const
{
    return template_record(*home, slot).count;
}

inline TemplateParameter Template::parameter(uint32_t i) const
{
    const Storage::TemplateRecord &t = template_record(*home, slot);
    check_element(i < t.count);
    return home->template_parameters[t.first.after(i)];
}

inline Optional<Declaration> Template::pattern() const
{
    return handle<Declaration>(*home, template_record(*home, slot).pattern);
}

inline Template Specialization::of() const
{
    return {*home, home->specializations[slot].of};
}

inline uint32_t Specialization::argument_count() const
{
    return home->specializations[slot].arguments.count;
}

inline TemplateArgument Specialization::argument(uint32_t i) const
{
    Run<TemplateArgument> run = home->specializations[slot].arguments;
    check_element(i < run.count);
    return home->template_arguments[run.first.after(i)];
}

inline Optional<Specialization> Function::specialization() const
{
    auto s = home->functions[home->declarations[slot].detail.function_record()]
                 .specialization;
    if (!s)
        return none_value;
    return Specialization(*home, *s);
}

inline Optional<Template> Template::first_partial() const
{
    return handle<Template>(*home, template_record(*home, slot).first_partial);
}

inline uint16_t Template::depth() const
{
    const Storage::TemplateRecord &t = template_record(*home, slot);
    if (t.count == 0) [[unlikely]]
        return depth_without_parameters();
    return home->template_parameters[t.first].position.depth;
}

inline Optional<Class> Declaration::as_class() const
{
    if (kind() != DeclarationKind::Class)
        return none_value;
    return Class(*home, slot);
}

inline Optional<DataMember> Declaration::as_data_member() const
{
    if (kind() != DeclarationKind::DataMember)
        return none_value;
    return DataMember(*home, slot);
}

inline Scope Class::members() const
{
    return {*home, record().members};
}

inline Optional<TemplateParameterKind>
Declaration::as_template_parameter() const
{
    if (kind() != DeclarationKind::TemplateParameter)
        return none_value;
    return template_parameter().kind;
}

inline bool Type::is_dependent() const
{
    if (auto record = stored_.compound_record())
        return home->compound_types[*record].dependent;
    auto enumeration = as_enumeration();
    return enumeration && enumeration->is_dependent();
}

inline Optional<SpecializationIndex> Type::as_dependent_specialization() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::DependentSpecialization)
        return none_value;
    return TypeInterner::specialization_of_bound(r.bound);
}

inline Optional<Template> Type::as_deduced_class() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::DeducedClass)
        return none_value;
    return Template(*home, TypeInterner::template_of_bound(r.bound));
}

inline Optional<Type> Declaration::as_type_alias() const
{
    if (kind() != DeclarationKind::TypeAlias)
        return none_value;
    return Type::bound(*home, variable_record(*home, slot).type);
}

inline Type ReferenceType::referred() const
{
    const Storage &storage = *reference.home;
    return Type::bound(
        storage,
        storage.compound_types[*reference.stored_.compound_record()].element);
}

inline Type PointerType::pointee() const
{
    const Storage &storage = *pointer.home;
    return Type::bound(
        storage,
        storage.compound_types[*pointer.stored_.compound_record()].element);
}

inline Optional<Enumeration> Declaration::as_enumeration() const
{
    if (kind() != DeclarationKind::Enumeration)
        return none_value;
    return Enumeration(*home, slot);
}

} // namespace cplusplus::sema
