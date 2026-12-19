/*
 * The names of a unit's symbols by the target's C++ ABI (AbiNames,
 * sema.h): Itanium's, or Microsoft's where its mangler has the rule.
 */
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{
bool AbiNames::symbol(sema::Declared e, common::Buffer *out, int variant,
                      common::Buffer *why) const
{
    /* the Microsoft target names what its mangler covers ([msvc.function]);
       no Microsoft rule: special members and the rest get Itanium's */
    if (tokens.files.behavior.microsoft_abi &&
        analysis.entity_table[e].special == Entity::SpecialMember::None) {
        size_t start = out->n;
        if (microsoft_symbol_name(analysis, tokens, e, out))
            return true;
        out->n = start; /* (what the refusal wrote is not kept) */
    }
    return itanium_symbol_name(analysis, tokens.pp, e, out, variant, why);
}

bool AbiNames::symbol(sema::Declared e, common::Buffer *out, int variant) const
{
    OwnedBuffer why;
    return symbol(e, out, variant, why.get());
}

/* no Microsoft rule: a thread-local needs no wrapper there */
bool AbiNames::thread_wrapper_symbol(sema::Declared e,
                                     common::Buffer *out) const
{
    return itanium_symbol_name(analysis, tokens.pp, e, out, 0);
}

/* no Microsoft rule */
bool AbiNames::reference_temporary(sema::Declared e, uint32_t index,
                                   common::Buffer *out) const
{
    return itanium_reference_temporary_name(analysis, tokens.pp, e, index, out);
}

/* no Microsoft rule: ??_R0 type descriptors, ??_R4 locators */
bool AbiNames::typeinfo(TypeIndex t, int what, common::Buffer *out) const
{
    return itanium_typeinfo_name(analysis, tokens.pp, t, what, out);
}

/* no Microsoft rule: ??_7 */
bool AbiNames::vtable(sema::Class c, common::Buffer *out) const
{
    return itanium_vtable_name(analysis, tokens.pp, c, out);
}

/* no Microsoft rule: the ABI has no VTT, a virtual base is reached through
   a vbtable (??_8) */
bool AbiNames::vtt(sema::Class c, common::Buffer *out) const
{
    return itanium_vtt_name(analysis, tokens.pp, c, out);
}

/* no Microsoft rule */
bool AbiNames::construction_vtable(sema::Class c, uint64_t offset,
                                   sema::Class base, common::Buffer *out) const
{
    return itanium_construction_vtable_name(analysis, tokens.pp, c, offset,
                                            base, out);
}

/* no Microsoft rule: ?$TSS0@ and _Init_thread_epoch */
bool AbiNames::guard_variable(sema::Declared e, common::Buffer *out) const
{
    return itanium_guard_variable_name(analysis, tokens.pp, e, out);
}

/* no Microsoft rule: ?f@C@@WBA@AEXXZ */
bool AbiNames::thunk(sema::Function f, int variant, int64_t adjustment,
                     int64_t vcall, int64_t result, common::Buffer *out) const
{
    return itanium_thunk_name(analysis, tokens.pp, f, variant, adjustment,
                              vcall, result, out);
}

/* no Microsoft rule */
void AbiNames::runtime_vtable(const char *name, common::Buffer *out) const
{
    itanium_runtime_vtable_name(analysis, tokens.pp, name, out);
}
} // namespace cplusplus
