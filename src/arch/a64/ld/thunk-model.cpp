/* arm64 range-extension thunks: their records and the (isec, reloc) -> thunk map (a part of the ELF linker, ld/ld-internal.h) */

#include "../../../ld/ld-internal.h"

namespace ld
{

/* ---------------- thunks ---------------- */

VPRIV void a64_ld_thunk_relocation_record(ld::Context *ctx, uint32_t isec,
                                          uint32_t ri, uint32_t th)
{
    ctx->inputs.sections.v[isec].thunked = true;
    ctx->relocations.thunk_redirects.insert_or_assign(
        common::pair_key(isec, ri), th);
}
VPRIV uint32_t a64_ld_thunk_relocation_find(ld::Context *ctx, uint32_t isec,
                                            uint32_t ri)
{
    auto at = ctx->relocations.thunk_redirects.find(common::pair_key(isec, ri));
    if (at == ctx->relocations.thunk_redirects.end())
        return LD_NONE;
    return at->second;
}

VPRIV uint64_t a64_ld_thunk_address(ld::Context *ctx, uint32_t t)
{
    ld::A64LdThunk *th = &ctx->relocations.thunks.v[t];
    return ld::input_section_address(ctx, th->thunk_section, th->offset);
}
VPRIV uint64_t a64_ld_thunk_destination(ld::Context *ctx, uint32_t t)
{
    ld::A64LdThunk *th = &ctx->relocations.thunks.v[t];
    if (th->global_symbol != LD_NONE)
        return ld::global_symbol_address(ctx, th->global_symbol) +
               static_cast<uint64_t>(th->addend);
    return ld::input_section_address(ctx, th->input_section, th->value) +
           static_cast<uint64_t>(th->addend);
}

VPRIV bool a64_ld_branch_is_in_range(uint64_t src, uint64_t dst)
{
    uint64_t range = 128 * 1024 * 1024;
    if (dst > src)
        return dst - src <= range - 4;
    return src - dst <= range;
}

} // namespace ld
