/* virtual-bases.cpp: virtual bases, this adjustments, thunks, deleting destructors, structor variants (emit-internal.h) */
#include <array>
#include "emit-internal.h"

namespace cplusplus::emission
{

/* [abi:vtable-ctor-vtt]: a virtual base's is one of the virtual VTTs,
   which only the complete object variants pass */
bool CEmitter::base_sub_vtt(sema::Class k, sema::Base b, uint32_t &index) const
{
    const Entity &base = analysis.entity_table[b];
    const sema::Class of = analysis.base_class_of(b);
    const sema::Class derived = k;
    index = UINT32_MAX;
    if (!of.has_virtual_bases())
        return true;
    uint64_t offset = base.details().offset;
    if (base.virtual_base)
        offset = vtable_layout.virtual_base_offset(derived, of);
    else if (base.enclosing != k)
        return true;
    index = vtable_layout.sub_vtt_index(derived, of, offset);
    return index != UINT32_MAX;
}

uint32_t CEmitter::vtt_group_index(sema::Class k, uint32_t group) const
{
    VttLayout layout;
    vtable_layout.vtt_of(k, layout);
    for (uint32_t i = 0; i < layout.entries.size(); i++)
        if (!layout.entries[i].table && layout.entries[i].group == group)
            return i;
    return UINT32_MAX;
}

cc::AstQualifiedType CEmitter::structor_type(EntityIndex e, TokenIndex at)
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
uint32_t CEmitter::thunk(sema::Function f, int64_t adjustment, TokenIndex at,
                         int64_t vcall, int variant, int64_t result)
{
    for (const ThunkRecord &t : thunks)
        if (t.f == f && t.adjustment == adjustment && t.vcall == vcall &&
            t.variant == variant && t.result == result)
            return t.symbol;
    OwnedBuffer name;
    if (!abi().thunk(f, variant, adjustment, vcall, result, name.get()))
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
    r.result = result;
    r.variant = variant;
    r.symbol = s;
    thunks.append(r);
    return s;
}

/* [msvc.member-pointers]: what a pointer to virtual member function f holds
   (the Microsoft ABI's vcall thunk, here named by the function's symbol and
   a prefix: no Microsoft rule yet): a weak function with f's signature that
   calls what f's slot of this's table holds */
uint32_t CEmitter::vcall_thunk(sema::Function f, TokenIndex at)
{
    for (const ThunkRecord &t : thunks)
        if (t.f == f && t.variant == 3)
            return t.symbol;
    OwnedBuffer name;
    if (!abi().symbol(f, name.get(), 2))
        return fail("a vcall thunk whose function's symbol is not mangled", at);
    OwnedBuffer full;
    common::buffer_string_append(full.get(), "_ZvcallThunk_");
    common::buffer_append(full.get(), name.data(), name.size());
    uint32_t flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                     cc::AstSymbolFlagComdat;
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolFunction, full.data(),
                                        full.size(), entity_type(f, at),
                                        cc::AstStorageNone, flags, 0);
    cc::ast_builder_toplevel(c, s);
    ThunkRecord r;
    r.f = f;
    r.variant = 3;
    r.symbol = s;
    thunks.append(r);
    return s;
}

/* the definitions of the vcall thunks asked for while a function was built
   (one is not built inside another's build) */
bool CEmitter::vcall_thunk_definitions()
{
    bool built = true;
    for (;;) {
        /* (a copy: the definition below may add thunks) */
        ThunkRecord r;
        bool found = false;
        for (ThunkRecord &t : thunks) {
            if (t.variant == 3 && !t.defined && !found) {
                t.defined = true;
                r = t;
                found = true;
            }
        }
        if (!found)
            break;
        const Entity &x = analysis.entity_table[r.f];
        cc::ast_builder_symbol_define(c, r.symbol);
        if (!direct_function(
                analysis.declared_of(r.f), r.symbol, TokenIndex(), 0,
                {.kind = codegen::Synthesis::Kind::Thunk,
                 .through_table = true,
                 .vcall = static_cast<int64_t>(x.details().vtable_slot) *
                          static_cast<int64_t>(analysis.pointer_size())}))
            built = false;
    }
    return built;
}

/* where virtual function f is defined: its thunks, one per adjustment
   its class's virtual table group has for it (a destructor's slot pair
   two, D1's and D0's) */
bool CEmitter::thunk_definitions(sema::Function f, TokenIndex at)
{
    const Entity &x = analysis.entity_table[f];
    Optional<const DynamicClass &> d =
        analysis.dynamic_of(x.enclosing.as_class().value());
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
            int64_t result = analysis.vtable_return_adjustments[slot];
            if (analysis.vtable_slots[slot] != f ||
                (!adjustment && !vcall && !result))
                continue;
            int variant = 2;
            if (x.special == Entity::SpecialMember::Destructor) {
                variant = 1;
                if (i && analysis.vtable_slots[slot - 1] == f)
                    variant = 0;
            }
            if (!variant && !deleting_destructor(f, at, false))
                return false;
            uint32_t s = thunk(f, adjustment, at, vcall, variant, result);
            if (!s)
                return false;
            /* (clang defines it whether or not a table of this class
               uses it: a derived class's may) */
            if (vcall)
                cc::ast_builder_symbol_keep(c, s);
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

/* a thunk a table needs and its function's class does not make (see
   vtables.cpp), once, weak and in a comdat: its body is built after the
   function being built (one is not built inside another's build) */
bool CEmitter::define_table_thunk(uint32_t s, TokenIndex at)
{
    for (ThunkRecord &t : thunks)
        if (t.symbol == s) {
            if (!t.defined && !t.deferred) {
                t.deferred = true;
                t.at = at;
                cc::ast_builder_symbol_flags_add(
                    c, s, cc::AstSymbolFlagWeak | cc::AstSymbolFlagComdat);
            }
            return true;
        }
    return true;
}

bool CEmitter::table_thunk_definitions()
{
    bool built = true;
    for (;;) {
        ThunkRecord r;
        bool found = false;
        for (ThunkRecord &t : thunks)
            if (t.deferred && !t.defined && !found) {
                t.defined = true;
                r = t;
                found = true;
            }
        if (!found)
            break;
        if (!thunk_body(r, r.at))
            built = false;
    }
    return built;
}

/* the thunk's definition: return f(adjusted this, arguments...), this
   adjusted by ((char *)this + adjustment) and then by the vcall offset
   *(ptrdiff_t *)(*(char **)this + vcall); a covariant one adds result to
   what f returns, a null pointer excepted */
bool CEmitter::thunk_body(const ThunkRecord &r, TokenIndex at)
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
        callee = special_callee(analysis.declared_of(f), at);
    else
        callee = symbol(analysis.declared_of(f), at, r.variant);
    if (!callee)
        return false;
    cc::ast_builder_symbol_flags_add(c, callee, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_define(c, r.symbol);
    return direct_function(
        analysis.declared_of(f), r.symbol, at, 0,
        {.kind = codegen::Synthesis::Kind::Thunk,
         .returns_this =
             x.special == Entity::SpecialMember::Destructor && r.variant != 0,
         .adjustment = r.adjustment,
         .vcall = r.vcall,
         .result_adjustment = r.result,
         .target = callee});
}

/*
 * [abi:mangling-special-ctor-dtor] D0, the deleting destructor of virtual
 * destructor e: its symbol, and
 * when define its definition (where e is defined): D1(this), then the
 * deallocation function of [class.dtor]/12 given this
 * (and the class's size when it takes one, [expr.delete]/11).
 */
bool CEmitter::deleting_destructor(sema::Declared e, TokenIndex at, bool define)
{
    const Entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, at, 0);
    if (!s)
        return false;
    if (!define)
        return true;
    const sema::Class k = x.enclosing.to_class();
    Optional<const DynamicClass &> d = analysis.dynamic_of(k);
    if (!d || !d->deallocation) {
        fail("a deleting destructor without a deallocation function", at);
        return false;
    }
    /* no C body: the symbols of the destructor and the deallocation
           function, which the direct builder calls */
    uint32_t freeing = symbol(analysis.declared_of(d->deallocation), at);
    uint32_t destroying = special_callee(e, at);
    if (!freeing || !destroying)
        return false;
    cc::ast_builder_symbol_flags_add(c, freeing, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_flags_add(c, destroying, cc::AstSymbolFlagUsed);
    /* [expr.delete]/6: a destroying operator delete (its second parameter
       the tag) destroys the object itself */
    const bool destroys =
        analysis.is_destroying_delete(analysis.function_of(d->deallocation));
    cc::ast_builder_symbol_define(c, s);
    return direct_function(e, s, at, 0,
                           {.kind = codegen::Synthesis::Kind::Deleting,
                            .target = destroying,
                            .deallocation = freeing,
                            .sized = d->deallocation_sized,
                            .destroying = destroys,
                            .size = analysis.entity_table[k].details().size});
}

/*
 * The complete object variant of a constructor or destructor of a class
 * with virtual bases.  A constructor's is its body with the virtual bases'
 * initialization; [impl.clang] a destructor's calls the base object
 * destructor with the class's own VTT, then destroys the virtual bases.
 */
bool CEmitter::complete_variant(sema::Declared e)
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
    uint32_t table = vtt(x.enclosing.to_class(), body.at);
    uint32_t base = symbol(e, body.at, 2);
    if (!table || !base)
        return false;
    cc::ast_builder_symbol_flags_add(c, base, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_define(c, complete);
    return direct_function(e, complete, body.at, 3);
}

bool CEmitter::complete_variants()
{
    return worklist.drain_variants([&](EntityIndex e) {
        return complete_variant(analysis.declared_of(e));
    });
}

bool CEmitter::with_virtual_bases(EntityIndex e) const
{
    return structor_with_virtual_bases(analysis.declared_of(e));
}

} // namespace cplusplus::emission
