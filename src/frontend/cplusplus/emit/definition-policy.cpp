/* definition-policy.cpp: whether and when a function's definition is emitted, from the analysis alone (definition-policy.h) */
#include "frontend/cplusplus/definition-policy.h"

namespace cplusplus
{

bool implicit_trivial_default_constructor(const SemanticAnalysis &analysis,
                                          EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    if (x.special != Entity::SpecialMember::Constructor || !x.implicit ||
        analysis.type_table[x.type.unqualified()].parameter_count)
        return false;
    bool known = true;
    return analysis.trivial_default_constructor(x.enclosing, known) && known;
}

DefinitionPolicy definition_policy(const SemanticAnalysis &analysis,
                                   EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    /* [dcl.constexpr]/2, [expr.const]/13: an immediate function has no code,
       its calls are its values: a member template's specialization is not
       lowered though used, nor are the immediate calls in its body, which
       are none of them immediate invocations.  (A virtual one's table entry
       would name it.) */
    if (x.kind == Entity::Kind::Function && x.immediate && !x.virtual_)
        return DefinitionPolicy::None;
    bool instantiated_member =
        x.enclosing &&
        analysis.entity_table[x.enclosing].kind == Entity::Kind::ClassType &&
        analysis.entity_table[x.enclosing].instantiation;
    /* ([abi:vague-inline]: an inline function is emitted where used, so
       one that nothing uses has no code, as clang makes none; an
       implicitly declared special member is inline, [class.default.ctor]/1,
       [class.copy.ctor]/10, [class.dtor]/8) */
    /* ([temp.explicit]/10: an explicit instantiation definition is
       emitted whether used or not: never dropped) */
    /* [ext:gnu_attributes] used, constructor and destructor: emitted
       though nothing refers to it */
    bool droppable = x.kind == Entity::Kind::Function && x.definition &&
                     !(x.gnu_flags & (GnuFlag::Used | GnuFlag::Constructor |
                                      GnuFlag::Destructor)) &&
                     analysis.explicitly_instantiated(e) !=
                         EntityDetails::InstantiationKind::Definition &&
                     (x.inline_ || x.implicit || instantiated_member ||
                      (x.linkage_of_name == Entity::Linkage::Internal &&
                       analysis.token_in_system_header(
                           analysis.semantics[x.definition].at)));
    if (droppable)
        return DefinitionPolicy::WhenUsed;
    return DefinitionPolicy::Always;
}

bool definition_waits_for_use(const SemanticAnalysis &analysis, EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    /* [basic.def.odr]/11: an inline function nothing odr-uses (the
       analysis found no need of it, emitted_functions_needed) has no code,
       as clang emits none; lowered after all only if a definition lowered
       since calls it */
    /* (a call of a trivial assignment operator copies the bytes where it
       is: only its address needs the function) */
    /* a prefix's droppable function waits for a use too: "needed" is the
       prefix's need, not this translation unit's */
    bool of_prefix =
        analysis.prefix_lazy && e.index() < analysis.prefix_entities &&
        /* (defined in the prefix, not only declared there) */
        analysis.semantics[x.definition].at.index() < analysis.prefix_tokens;
    return (x.inline_ || of_prefix) &&
           (of_prefix || !x.member_definition_needed || x.trivial_assignment ||
            implicit_trivial_default_constructor(analysis, e));
}

} // namespace cplusplus
