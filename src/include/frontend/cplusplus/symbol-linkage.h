#ifndef VCC_CPLUSPLUS_SYMBOL_LINKAGE_H
#define VCC_CPLUSPLUS_SYMBOL_LINKAGE_H

/*
 * The linkage of the symbol of a function or a variable that is not local
 * to a function, from the analysis alone (doc/PLAN-cxx-emit.md U2b): what
 * the object file's symbol is, where the C lowering used to compute it
 * while building a C symbol.
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

enum class SymbolStorage : uint8_t {
    /* external linkage, defined here or not yet known */
    External,
    /* a symbol no other translation unit sees */
    Local,
    /* declared here, defined elsewhere (a variable) */
    Declared,
};

struct SymbolLinkage {
    SymbolStorage storage = SymbolStorage::External;
    /* emitted where referenced, weak, in a COMDAT group (linkonce_odr) */
    bool linkonce = false;
    /* weak, in a COMDAT group, emitted whether used or not (weak_odr) */
    bool weak = false;
    bool comdat = false;
};

/* whether t is made from a class with no linkage (an unnamed class no
   typedef names, [basic.link]/4) */
bool type_without_linkage(const SemanticAnalysis &analysis, QualifiedType t);

SymbolLinkage symbol_linkage_of(const SemanticAnalysis &analysis,
                                EntityIndex e);

} // namespace cplusplus

#endif
