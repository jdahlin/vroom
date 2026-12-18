/* call-rules.cpp: how a class is passed, returned and built, from the analysis alone (call-rules.h) */
#include "frontend/cplusplus/call-rules.h"

namespace cplusplus
{

static bool class_type_of(const SemanticAnalysis &analysis, QualifiedType t,
                          EntityIndex *entity)
{
    const Type &r = analysis.type_table[t.unqualified()];
    if (r.kind != Type::Kind::ClassType ||
        analysis.entity_table[r.entity].kind != Entity::Kind::ClassType)
        return false;
    *entity = r.entity;
    return true;
}

bool passed_indirectly(QualifiedType t)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           !analysis.passes_in_registers(analysis.class_of(k));
}

bool nontrivial_object(QualifiedType t)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    if (passed_indirectly(t))
        return true;
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           !analysis.trivial_class(analysis.class_of(k));
}

bool result_in_memory(QualifiedType t)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    if (passed_indirectly(t))
        return true;
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           analysis.entity_table[k].details().size > 16 && holds_address(k);
}

bool built_in_place(QualifiedType t)
{
    return nontrivial_object(t) || result_in_memory(t);
}

bool holds_address(EntityIndex class_entity)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[class_entity];
    for (sema::Field member : analysis.members_of(x)) {
        QualifiedType t = analysis.entity_table[member].type;
        while (analysis.type_table[t.unqualified()].kind == Type::Kind::Array)
            t = analysis.type_table[t.unqualified()].operand;
        const Type &r = analysis.type_table[t.unqualified()];
        if (r.kind == Type::Kind::Pointer ||
            r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            return true;
        EntityIndex k;
        if (class_type_of(analysis, t, &k) && holds_address(k))
            return true;
    }
    return false;
}

bool drops_trivial_abi(QualifiedType t)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           analysis.passes_by_dropped_trivial_abi(analysis.class_of(k));
}

QualifiedType member_object_type(EntityIndex function)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[function];
    return QualifiedType::make(
        analysis.entity_table[x.enclosing].type.unqualified(),
        object_cv(x.member_cv));
}

bool indirect_parameter(EntityIndex e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    return x.kind == Entity::Kind::Variable && x.enclosing &&
           analysis.entity_table[x.enclosing].kind ==
               Entity::Kind::BlockScope &&
           analysis.entity_table[x.enclosing].parameter_scope &&
           passed_indirectly(x.type);
}

} // namespace cplusplus
