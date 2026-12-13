/* virtual-bases.cpp: virtual bases, this adjustments, thunks, deleting destructors, structor variants (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* [abi:vtable-ctor-vtt]: a virtual base's is one of the virtual VTTs,
   which only the complete object variants pass */
bool CLowering::base_sub_vtt(EntityIndex k, EntityIndex b,
                             uint32_t &index) const
{
    const Entity &base = analysis.entity_table[b];
    EntityIndex of = record(base.type).entity;
    index = UINT32_MAX;
    if (!analysis.entity_table[of].details().virtual_base_count)
        return true;
    uint64_t offset = base.details().offset;
    if (base.virtual_base)
        offset = vtable_layout.virtual_base_offset(k, of);
    else if (base.enclosing != k)
        return true;
    index = vtable_layout.sub_vtt_index(k, of, offset);
    return index != UINT32_MAX;
}

uint32_t CLowering::vtt_group_index(EntityIndex k, uint32_t group) const
{
    VttLayout layout;
    vtable_layout.vtt_of(k, layout);
    for (uint32_t i = 0; i < layout.entries.size(); i++)
        if (!layout.entries[i].table && layout.entries[i].group == group)
            return i;
    return UINT32_MAX;
}

cc::AstQualifiedType CLowering::structor_type(EntityIndex e, TokenIndex at)
{
    const Entity &x = analysis.entity_table[e];
    const struct Type &f = record(x.type);
    OwnedArray<cc::AstQualifiedType> parameters;
    parameters.append(
        pointer_to(type(analysis.entity_table[x.enclosing].type, at)));
    parameters.append(pointer_to(cc::ast_builder_type_pointer(c, void_type)));
    CheckedSpan<const QualifiedType> p =
        analysis.type_table.parameters(x.type.unqualified());
    for (uint32_t i = 0; i < f.parameter_count; i++)
        parameters.append(parameter_type(p[i], at));
    return cc::ast_builder_type_function(c, type(f.operand, at),
                                         parameters.data(),
                                         f.parameter_count + 2, f.variadic);
}

/*
 * [abi:mangling-special-thunks]: a thunk of f.  A non-virtual one "adjusts
 * the this pointer by a constant offset" and calls f, named _ZThn <offset>
 * _ <f's encoding>; a virtual one adjusts it by the vcall offset its
 * virtual table has ([abi:vtable-components]: "the vcall offset ... is
 * used to adjust this"), named _ZTv 0 _ n<vcall offset's offset> _ <f's
 * encoding>; a destructor's for its complete object (D1) or deleting (D0)
 * variant.  It is defined where f is (with f's linkage), declared
 * elsewhere.
 */
uint32_t CLowering::thunk(EntityIndex f, int64_t adjustment, TokenIndex at,
                          int64_t vcall, int variant)
{
    for (const ThunkRecord &t : thunks)
        if (t.f == f && t.adjustment == adjustment && t.vcall == vcall &&
            t.variant == variant)
            return t.symbol;
    OwnedBuffer name;
    if (!itanium_thunk_name(analysis, tokens.pp, f, variant, adjustment, vcall,
                            name.get()))
        return fail("a thunk whose function's symbol is not mangled", at);
    /* f's linkage, as symbol() gives it */
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    symbol_linkage(f, storage, flags);
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                                        name.size(), entity_type(f, at),
                                        storage, flags, 0);
    symbol_visibility(f, s);
    cc::ast_builder_toplevel(c, s);
    ThunkRecord r;
    r.f = f;
    r.adjustment = adjustment;
    r.vcall = vcall;
    r.variant = variant;
    r.symbol = s;
    thunks.append(r);
    return s;
}

/* where virtual function f is defined: its thunks, one per adjustment
   its class's virtual table group has for it (a destructor's slot pair
   two, D1's and D0's) */
bool CLowering::thunk_definitions(EntityIndex f, TokenIndex at)
{
    const Entity &x = analysis.entity_table[f];
    Optional<const DynamicClass &> d = analysis.dynamic_of(x.enclosing);
    if (!d)
        return true;
    for (uint32_t g = 0; g < d->group_count; g++) {
        /* a copy: thunk() and the definitions below do not touch the
           analysis, but keep no reference across them */
        const VtableGroup group = analysis.vtable_groups[d->first_group + g];
        for (uint32_t i = 0; i < group.slot_count; i++) {
            uint32_t slot = group.first_slot + i;
            int64_t adjustment = analysis.vtable_adjustments[slot];
            int64_t vcall = vtable_layout.vcall_offset_offset(group, i);
            if (analysis.vtable_slots[slot] != f || (!adjustment && !vcall))
                continue;
            int variant = 2;
            if (x.special == Entity::SpecialMember::Destructor) {
                variant = 1;
                if (i && analysis.vtable_slots[slot - 1] == f)
                    variant = 0;
            }
            if (!variant && !deleting_destructor(f, at, false))
                return false;
            uint32_t s = thunk(f, adjustment, at, vcall, variant);
            if (!s)
                return false;
            ThunkRecord r;
            bool done = false;
            for (ThunkRecord &t : thunks)
                if (t.symbol == s) {
                    done = t.defined;
                    t.defined = true;
                    r = t;
                }
            if (!done && !thunk_body(r, at))
                return false;
        }
    }
    return true;
}

/* the thunk's definition: return f(adjusted this, arguments...), this
   adjusted by ((char *)this + adjustment) and then by the vcall offset
   *(ptrdiff_t *)(*(char **)this + vcall) */
bool CLowering::thunk_body(const ThunkRecord &r, TokenIndex at)
{
    EntityIndex f = r.f;
    const Entity &x = analysis.entity_table[f];
    const struct Type &ft = record(x.type);
    if (ft.variadic)
        return fail("a thunk of a variadic function", at);
    /* the direct builder alone: no C body, only the symbol of the
           function it calls */
    uint32_t callee = 0;
    if (x.special == Entity::SpecialMember::Destructor && r.variant == 1)
        callee = special_callee(f, at);
    else
        callee = symbol(f, at, r.variant);
    if (!callee)
        return false;
    cc::ast_builder_symbol_flags_add(c, callee, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_body(c, r.symbol, block());
    cc::ast_builder_symbol_flags_add(c, r.symbol, cc::AstSymbolFlagDefined);
    return direct_function(
        f, r.symbol, at, 0,
        {.kind = codegen::Synthesis::Kind::Thunk,
         .returns_this =
             x.special == Entity::SpecialMember::Destructor && r.variant != 0,
         .adjustment = r.adjustment,
         .vcall = r.vcall,
         .target = callee});
}

/*
 * [abi:mangling-special-ctor-dtor] D0, the deleting destructor of virtual
 * destructor e: its symbol, and
 * when define its definition (where e is defined): D1(this), then the
 * deallocation function of [class.dtor]/12 given this
 * (and the class's size when it takes one, [expr.delete]/11).
 */
bool CLowering::deleting_destructor(EntityIndex e, TokenIndex at, bool define)
{
    const Entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, at, 0);
    if (!s)
        return false;
    if (!define)
        return true;
    EntityIndex k = x.enclosing;
    Optional<const DynamicClass &> d = analysis.dynamic_of(k);
    if (!d || !d->deallocation) {
        fail("a deleting destructor without a deallocation function", at);
        return false;
    }
    /* no C body: the symbols of the destructor and the deallocation
           function, which the direct builder calls */
    uint32_t freeing = symbol(d->deallocation, at);
    uint32_t destroying = special_callee(e, at);
    if (!freeing || !destroying)
        return false;
    cc::ast_builder_symbol_flags_add(c, freeing, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_flags_add(c, destroying, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_body(c, s, block());
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    return direct_function(e, s, at, 0,
                           {.kind = codegen::Synthesis::Kind::Deleting,
                            .target = destroying,
                            .deallocation = freeing,
                            .sized = d->deallocation_sized,
                            .size = analysis.entity_table[k].details().size});
}

/*
 * The complete object variant of a constructor or destructor of a class
 * with virtual bases.  A constructor's is its body with the virtual bases'
 * initialization; [impl.clang] a destructor's calls the base object
 * destructor with the class's own VTT, then destroys the virtual bases.
 */
bool CLowering::complete_variant(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &body = node(x.definition);
    uint32_t complete = symbol(e, body.at, 1);
    if (!complete)
        return false;
    if (x.special != Entity::SpecialMember::Destructor)
        return definition_body(e, complete, 1);
    /* no C body: the class's VTT and the base object destructor, which
           the direct builder calls */
    uint32_t table = vtt(x.enclosing, body.at);
    uint32_t base = symbol(e, body.at, 2);
    if (!table || !base)
        return false;
    cc::ast_builder_symbol_flags_add(c, base, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_body(c, complete, block());
    cc::ast_builder_symbol_flags_add(c, complete, cc::AstSymbolFlagDefined);
    return direct_function(e, complete, body.at, 3);
}

bool CLowering::complete_variants()
{
    return worklist.drain_variants(
        [&](EntityIndex e) { return complete_variant(e); });
}

bool CLowering::with_virtual_bases(EntityIndex e) const
{
    return structor_with_virtual_bases(analysis, e);
}

} // namespace cplusplus::lowering
