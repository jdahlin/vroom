/* symbol-rules.cpp: when an entity has a symbol and which structor variant a use names, from the analysis alone (symbol-rules.h) */
#include "frontend/cplusplus/symbol-rules.h"
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus
{

SymbolRefusal symbol_refusal_early(sema::Declared e, bool declaring, bool made)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    if (x.details().unsupported_body && !declaring)
        return SymbolRefusal::UnsupportedBody;
    if (x.automatic_variable() && !x.defined && !declaring && !made)
        return SymbolRefusal::AggregateMemberInitializer;
    if (x.member_body_deferred && !declaring &&
        analysis.explicitly_instantiated(analysis.declared_of(e)) !=
            EntityDetails::InstantiationKind::Declaration)
        return SymbolRefusal::DeferredMemberBody;
    return SymbolRefusal::None;
}

SymbolRefusal symbol_refusal_entity(sema::Declared e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Function && x.kind != Entity::Kind::Variable)
        return SymbolRefusal::NotFunctionOrVariable;
    if (x.kind == Entity::Kind::Function && x.deleted)
        return SymbolRefusal::DeletedFunction;
    if (x.kind == Entity::Kind::Variable && x.nonstatic_member)
        return SymbolRefusal::NonstaticDataMember;
    return SymbolRefusal::None;
}

bool structor_with_virtual_bases(sema::Declared e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    return x.special != Entity::SpecialMember::None &&
           analysis.entity_table[x.enclosing].details().virtual_base_count;
}

int structor_variant_used(sema::Declared e, int variant, bool aliases)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    if (variant == 1 && x.special != Entity::SpecialMember::None &&
        !x.inline_ && aliases && !structor_with_virtual_bases(e) &&
        symbol_linkage_of(e).storage == SymbolStorage::Local)
        return 2;
    return variant;
}

bool has_mutable_subobject(QualifiedType type)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    QualifiedType object = type;
    while (analysis.type_table[object.unqualified()].kind == Type::Kind::Array)
        object = analysis.type_table[object.unqualified()].operand;
    const Type &t = analysis.type_table[object.unqualified()];
    if (t.kind != Type::Kind::ClassType)
        return false;
    const sema::Class walked_class = analysis.class_of(t.entity);
    for (sema::Field member : walked_class.members()) {
        const Entity &m = analysis.entity_table[member];
        if (m.mutable_member || has_mutable_subobject(m.type))
            return true;
    }
    return false;
}

/* a static-storage variable with a definition whose type is const (an
   array's const is its elements') */
bool symbol_object_const(sema::Declared e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || x.automatic || !x.definition)
        return false;
    QualifiedType object = x.type;
    while (analysis.type_table[object.unqualified()].kind == Type::Kind::Array)
        object = analysis.type_table[object.unqualified()].operand;
    return object.cv().has(cv_const);
}

/* [basic.start.static]/2: an object of static storage duration initialized
   dynamically is written at start-up, so not in read-only memory whatever
   its type's cv-qualifiers; nor is one whose class has a destructor that
   runs, [class.dtor]/5: "const and volatile semantics are not applied on
   an object under destruction"; nor is an object with a mutable
   subobject, [dcl.stc]/8 */
bool symbol_object_written(sema::Declared e, bool constant_initializer)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    QualifiedType element;
    const QualifiedType type = analysis.entity_table[e].type;
    return !constant_initializer ||
           analysis.emitted_destructor(type, element) ||
           has_mutable_subobject(type);
}

} // namespace cplusplus
