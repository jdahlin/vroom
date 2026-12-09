#ifndef VCC_CPLUSPLUS_DEFINITION_POLICY_H
#define VCC_CPLUSPLUS_DEFINITION_POLICY_H

/*
 * Whether a function's definition is emitted, and when, from the analysis
 * alone ([abi:vague-inline], doc/PLAN-cxx-emit.md U4).  What a use found
 * before or after is the unit driver's.
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

enum class DefinitionPolicy : uint8_t {
    /* no code at all: an immediate function ([expr.const]/13) */
    None,
    /* emitted whether used or not */
    Always,
    /* may be dropped when unused (not necessarily deferred): an inline function, an implicit special member,
       a member of an instantiated class, an internal one of a system header;
       an explicit instantiation definition, a used, constructor or destructor
       attribute make one Always */
    WhenUsed,
};

DefinitionPolicy definition_policy(const SemanticAnalysis &analysis,
                                   EntityIndex e);

/* a WhenUsed function that no use has asked for yet waits for one (its
   definition is lowered when a lowered definition calls it) rather than
   being lowered at once */
bool definition_waits_for_use(const SemanticAnalysis &analysis, EntityIndex e);

/* an implicitly declared default constructor of a class whose default
   construction is trivial */
bool implicit_trivial_default_constructor(const SemanticAnalysis &analysis,
                                          EntityIndex e);

} // namespace cplusplus

#endif
