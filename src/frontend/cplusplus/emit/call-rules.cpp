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

bool passed_indirectly(const SemanticAnalysis &analysis, QualifiedType t)
{
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           !analysis.passes_in_registers(analysis.class_of(k));
}

bool nontrivial_object(const SemanticAnalysis &analysis, QualifiedType t)
{
    if (passed_indirectly(analysis, t))
        return true;
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           !analysis.trivial_class(analysis.class_of(k));
}

bool result_in_memory(const SemanticAnalysis &analysis, QualifiedType t)
{
    if (passed_indirectly(analysis, t))
        return true;
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           analysis.entity_table[k].details().size > 16 &&
           holds_address(analysis, k);
}

bool built_in_place(const SemanticAnalysis &analysis, QualifiedType t)
{
    return nontrivial_object(analysis, t) || result_in_memory(analysis, t);
}

bool holds_address(const SemanticAnalysis &analysis, EntityIndex class_entity)
{
    const Entity &x = analysis.entity_table[class_entity];
    for (EntityIndex member : analysis.members_of(x)) {
        QualifiedType t = analysis.entity_table[member].type;
        while (analysis.type_table[t.unqualified()].kind == Type::Kind::Array)
            t = analysis.type_table[t.unqualified()].operand;
        const Type &r = analysis.type_table[t.unqualified()];
        if (r.kind == Type::Kind::Pointer ||
            r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            return true;
        EntityIndex k;
        if (class_type_of(analysis, t, &k) && holds_address(analysis, k))
            return true;
    }
    return false;
}

bool drops_trivial_abi(const SemanticAnalysis &analysis, QualifiedType t)
{
    EntityIndex k;
    return class_type_of(analysis, t, &k) &&
           analysis.passes_by_dropped_trivial_abi(analysis.class_of(k));
}

QualifiedType member_object_type(const SemanticAnalysis &analysis,
                                 EntityIndex function)
{
    const Entity &x = analysis.entity_table[function];
    return QualifiedType::make(
        analysis.entity_table[x.enclosing].type.unqualified(),
        object_cv(x.member_cv));
}

bool indirect_parameter(const SemanticAnalysis &analysis, EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    return x.kind == Entity::Kind::Variable && x.enclosing &&
           analysis.entity_table[x.enclosing].kind ==
               Entity::Kind::BlockScope &&
           analysis.entity_table[x.enclosing].parameter_scope &&
           passed_indirectly(analysis, x.type);
}

} // namespace cplusplus
