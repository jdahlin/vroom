#ifndef VCC_CPLUSPLUS_SYMBOL_ATTRIBUTES_H
#define VCC_CPLUSPLUS_SYMBOL_ATTRIBUTES_H

/*
 * What an entity's GNU attributes and exception specification ask of its
 * symbol, from the analysis alone (doc/PLAN-cxx-emit.md U2b).
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

enum class PreserveRegisters : uint8_t { None, All, Most };

struct SymbolAttributes {
    bool noinline = false;
    bool always_inline = false;
    bool nodebug = false;
    bool noreturn = false;
    /* [except.spec]/1-2: no exception leaves it */
    bool nothrow = false;
    /* a weak definition may be replaced at link time (and so is not inlined) */
    bool weak = false;
    /* the linker keeps one of its definitions (a COMDAT) */
    bool selectany = false;
    /* an inline gnu_inline function: C's GNU extern inline */
    bool gnu_inline = false;
    PreserveRegisters preserve = PreserveRegisters::None;
    /* emitted though nothing refers to it */
    bool keep = false;
    /* an entry of .init_array / .fini_array, where the function is defined */
    bool constructor = false;
    bool destructor = false;
    uint32_t priority = 0;
    /* cleanup: the function called with the variable's address; none: 0 */
    EntityIndex cleanup;
    /* the section attribute's string-literal token (with its quotes) */
    TokenIndex section;
    uint32_t alignment = 0;
};

SymbolAttributes symbol_attributes_of(sema::Declared e);

} // namespace cplusplus

#endif
