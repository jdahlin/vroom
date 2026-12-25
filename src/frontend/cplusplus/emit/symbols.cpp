/* symbols.cpp: symbols: functions and variables, constructors and destructors called (emit-internal.h) */
#include "emit-internal.h"
#include "common/span.h"

namespace cplusplus::emission
{

/* ---- symbols -------------------------------------------------------- */

/* [abi:mangling-special-ctor-dtor]: an inline constructor or destructor
   is emitted as its base object variant alone, which its calls use (clang
   makes the complete object one an alias of it); another's calls use the
   complete object variant */
uint32_t CEmitter::special_callee(sema::Declared e, TokenIndex at)
{
    int variant = 1;
    const Entity &x = analysis.entity_table[e];
    /* (an abstract class is constructed and destroyed as a base subobject
       alone, and clang makes no complete object variant of it) */
    bool abstract =
        x.special != Entity::SpecialMember::None &&
        analysis.abstract_class(analysis.entity_table[x.enclosing].type);
    if ((x.inline_ || abstract) && !with_virtual_bases(e))
        variant = 2;
    uint32_t s = symbol(e, at, variant);
    if (s)
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    return s;
}

/* [temp.param]/8: a template parameter object's value */
bool CEmitter::parameter_object_data(uint32_t s, EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    return raw_object(s, x.type, x.definition, e);
}

/* [ext:clang_vla]: the direct builder evaluates a variable length array's bound
   itself; the C type only needs a size node, which nothing reads */
uint32_t CEmitter::variable_bound(SemanticIndex bound)
{
    return cc::ast_builder_integer(
        c, cc::ast_builder_type_basic(cc::AstTypeLong), 1);
}

} // namespace cplusplus::emission
