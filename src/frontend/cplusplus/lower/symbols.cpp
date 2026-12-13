/* symbols.cpp: symbols: functions and variables, constructors and destructors called (lower-internal.h) */
#include "lower-internal.h"
#include "common/span.h"

namespace cplusplus::lowering
{

/* ---- symbols -------------------------------------------------------- */

/* [abi:mangling-special-ctor-dtor]: an inline constructor or destructor
   is emitted as its base object variant alone, which its calls use (clang
   makes the complete object one an alias of it); another's calls use the
   complete object variant */
uint32_t CLowering::special_callee(EntityIndex e, TokenIndex at)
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

/* whether e is a trivial default constructor, an entity only for its access
   (X() = default that is not public): [class.default.ctor]/3, it performs
   nothing, so nothing calls it and, as clang, no code is made for it */
bool CLowering::trivial_default_constructor_entity(EntityIndex e) const
{
    return implicit_trivial_default_constructor(analysis, e);
}

uint32_t CLowering::special_call(EntityIndex e, uint32_t object,
                                 CheckedSpan<const uint32_t> arguments,
                                 TokenIndex at, uint32_t vtt_argument)
{
    if (object && !vtt_argument && trivial_default_constructor_entity(e))
        return cast(object, void_type, cc::AstCastVoid);
    uint32_t s = 0;
    cc::AstQualifiedType f = 0;
    if (vtt_argument) {
        /* the base object variant, given its sub-VTT */
        s = symbol(e, at, 2);
        if (s)
            cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
        f = structor_type(e, at);
    } else {
        s = special_callee(e, at);
        f = entity_type(e, at);
    }
    if (!s || !object)
        return 0;
    note_call_may_throw(e, analysis.entity_table[e].type);
    uint32_t callee = cast(make(cc::AstNodeVariable, f, s, 0, 0, 0, 0),
                           pointer_to(f), cc::AstCastFunctionDecay);
    OwnedArray<uint32_t> all;
    all.append(object);
    if (vtt_argument)
        all.append(vtt_argument);
    for (uint32_t argument : arguments)
        all.append(argument);
    auto n = all.size();
    uint32_t made = make(cc::AstNodeCall, void_type, callee,
                         cc::ast_builder_list(c, all.data(), n), n, 0, 0);
    psabi_constructor_call(at, made);
    return made;
}

/* [temp.param]/8: a template parameter object's value */
bool CLowering::parameter_object_data(uint32_t s, EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    return raw_object(s, x.type, x.definition, e);
}

/* [ext:clang_vla]: the direct builder evaluates a variable length array's bound
   itself; the C type only needs a size node, which nothing reads */
uint32_t CLowering::variable_bound(SemanticIndex bound)
{
    return cc::ast_builder_integer(
        c, cc::ast_builder_type_basic(cc::AstTypeLong), 1);
}

} // namespace cplusplus::lowering
