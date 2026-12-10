#ifndef VCC_CPLUSPLUS_SYMBOL_RULES_H
#define VCC_CPLUSPLUS_SYMBOL_RULES_H

/*
 * When an entity has a symbol at all and which variant of a constructor or
 * destructor a use names, from the analysis alone (doc/PLAN-cxx-emit.md
 * U2a).  What each refusal says and what the lowering does with it stays
 * with the caller.
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

enum class SymbolRefusal : uint8_t {
    None,
    /* [temp.inst]/4: the definition of a member function used has a
       construct the analysis has no rules for */
    UnsupportedBody,
    /* [dcl.init.aggr]/5.1: the `this` of a default member initializer
       analysed for an aggregate's value: no object of it is made */
    AggregateMemberInitializer,
    /* a template member whose definition was not instantiated */
    DeferredMemberBody,
    NotFunctionOrVariable,
    /* [dcl.fct.def.delete]/2: a deleted function is never called in a
       well-formed program */
    DeletedFunction,
    NonstaticDataMember,
};

/* the refusals that come before anything is looked up: declaring: symbols
   are being declared only (no body is needed); made: e's symbol exists */
SymbolRefusal symbol_refusal_early(const SemanticAnalysis &analysis,
                                   EntityIndex e, bool declaring, bool made);

/* the refusals of what e is */
SymbolRefusal symbol_refusal_entity(const SemanticAnalysis &analysis,
                                    EntityIndex e);

/* a constructor or destructor of a class with virtual bases */
bool structor_with_virtual_bases(const SemanticAnalysis &analysis,
                                 EntityIndex e);

/* [impl.clang] (-mconstructor-aliases, every ELF target): the complete
   object variant (1) of a structor with internal linkage and no virtual
   base is not an alias but the base object one (2) itself: clang replaces
   a discardable symbol's uses (ItaniumCXXABI's RAUW).  aliases: the target
   is not Darwin or Windows. */
int structor_variant_used(const SemanticAnalysis &analysis, EntityIndex e,
                          int variant, bool aliases);

/* [dcl.stc]/8: a class (or array of it) with a mutable subobject */
bool has_mutable_subobject(const SemanticAnalysis &analysis,
                           QualifiedType type);

/* a variable with static storage and a definition whose type is const */
bool symbol_object_const(const SemanticAnalysis &analysis, EntityIndex e);

/* such an object is nevertheless written (at start-up, on destruction or
   through a mutable member), so it is not in read-only memory;
   constant_initializer: its initializer is a constant (the code
   generator's verdict) */
bool symbol_object_written(const SemanticAnalysis &analysis, EntityIndex e,
                           bool constant_initializer);

} // namespace cplusplus

#endif
