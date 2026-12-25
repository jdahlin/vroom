/* definition-policy.cpp: whether and when a function's or variable's definition is emitted, from the analysis alone (definition-policy.h) */
#include "frontend/cplusplus/definition-policy.h"
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus
{

bool implicit_trivial_default_constructor(EntityIndex e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    return x.special == Entity::SpecialMember::Constructor && x.implicit &&
           x.trivial &&
           !analysis.type_table[x.type.unqualified()].parameter_count;
}

/* whether variable e is implicitly instantiated, a member of a class
   template's specialization or a variable template's specialization, and
   nothing requires its definition.  [temp.inst]/4: "the initialization (and any
   associated side effects) of a static data member does not occur unless the
   static data member is itself used in a way that requires the definition of
   the static data member to exist": the uses in functions that nothing calls
   are such, but not those in ones that are not instantiated.  (A thread's
   object is initialized where it is used in any case.) */
static bool static_member_unneeded(EntityIndex e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    if (x.member_definition_needed || x.c11_thread_local ||
        (x.gnu_flags & GnuFlag::Used) ||
        analysis.explicitly_instantiated(analysis.declared_of(e)) !=
            EntityDetails::InstantiationKind::None)
        return false;
    if (x.instantiation)
        return !analysis.is_explicit_specialization(analysis.variable_of(e));
    /* (its class, and the classes that one is nested in) */
    for (auto scope = x.enclosing; !scope.is_global();
         scope = analysis.entity_table[scope].enclosing) {
        const Entity &c = analysis.entity_table[scope];
        if (c.kind != Entity::Kind::ClassType ||
            analysis.is_explicit_specialization(scope.to_class()))
            return false;
        if (c.instantiation)
            return true;
    }
    return false;
}

DefinitionPolicy definition_policy(EntityIndex e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    /* [dcl.constexpr]/2, [expr.const]/13: an immediate function has no code,
       its calls are its values: a member template's specialization is not
       lowered though used, nor are the immediate calls in its body, which
       are none of them immediate invocations.  (A virtual one's table entry
       would name it.) */
    if (x.kind == Entity::Kind::Function && x.immediate && !x.virtual_)
        return DefinitionPolicy::None;
    bool instantiated_member =
        !x.enclosing.is_global() &&
        analysis.entity_table[x.enclosing].kind == Entity::Kind::ClassType &&
        analysis.entity_table[x.enclosing].instantiation;
    if (x.kind == Entity::Kind::Variable) {
        if (static_member_unneeded(e))
            return DefinitionPolicy::WhenUsed;
        return DefinitionPolicy::Always;
    }
    /* ([abi:vague-inline]: an inline function is emitted where used, so
       one that nothing uses has no code, as clang makes none; an
       implicitly declared special member is inline, [class.default.ctor]/1,
       [class.copy.ctor]/10, [class.dtor]/8) */
    /* ([temp.explicit]/10: an explicit instantiation definition is
       emitted whether used or not: never dropped) */
    /* [ext:gnu_attributes] used, constructor and destructor: emitted
       though nothing refers to it */
    bool droppable =
        x.kind == Entity::Kind::Function && x.definition &&
        !(x.gnu_flags &
          (GnuFlag::Used | GnuFlag::Constructor | GnuFlag::Destructor)) &&
        analysis.explicitly_instantiated(analysis.declared_of(e)) !=
            EntityDetails::InstantiationKind::Definition &&
        (x.inline_ || x.implicit || instantiated_member ||
         symbol_linkage_of(analysis.declared_of(e)).storage ==
             SymbolStorage::Local);
    if (droppable)
        return DefinitionPolicy::WhenUsed;
    return DefinitionPolicy::Always;
}

bool definition_waits_for_use(EntityIndex e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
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
    /* ([abi:vague-inline] likewise a function with internal linkage:
       clang emits it where used, with its static locals) */
    if (x.kind == Entity::Kind::Function &&
        x.special == Entity::SpecialMember::None &&
        symbol_linkage_of(analysis.declared_of(e)).storage ==
            SymbolStorage::Local)
        return true;
    return (x.inline_ || of_prefix) &&
           (of_prefix || !x.member_definition_needed || x.trivial ||
            implicit_trivial_default_constructor(e) ||
            (x.special == Entity::SpecialMember::Destructor &&
             analysis.elided_destructor(analysis.function_of(e))));
}

} // namespace cplusplus
