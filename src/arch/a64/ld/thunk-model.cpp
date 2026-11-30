/* arm64 range-extension thunks: their records and the (isec, reloc) -> thunk map (a part of the ELF linker, ld/ld-internal.h) */

#include "../../../ld/ld-internal.h"

namespace ld
{

/* ---------------- thunks ---------------- */

VPRIV void a64_ld_thunk_relocation_record(ld::Context *ctx, uint32_t isec,
                                          uint32_t ri, uint32_t th)
{
    if (!ctx->relocations.thunk_redirect_keys ||
        ctx->relocations.thunk_redirect_count * 2 >=
            ctx->relocations.thunk_redirect_mask) {
        uint32_t nm;
        if (ctx->relocations.thunk_redirect_keys) {
            nm = ctx->relocations.thunk_redirect_mask * 2 + 1;
        } else {
            nm = 1023;
        }
        uint64_t *nk = static_cast<uint64_t *>(
            ld::region_alloc(static_cast<uint64_t>(nm + 1) * 8));
        uint32_t *nv = static_cast<uint32_t *>(
            ld::region_alloc(static_cast<uint64_t>(nm + 1) * 4));
        memset(nk, 0xff, static_cast<uint64_t>(nm + 1) * 8);
        for (uint32_t i = 0; ctx->relocations.thunk_redirect_keys &&
                             i <= ctx->relocations.thunk_redirect_mask;
             i++)
            if (ctx->relocations.thunk_redirect_keys[i] != UINT64_MAX) {
                uint32_t j = static_cast<uint32_t>(
                                 ctx->relocations.thunk_redirect_keys[i] *
                                     0x9E3779B97F4A7C15ULL >>
                                 32) &
                             nm;
                while (nk[j] != UINT64_MAX)
                    j = (j + 1) & nm;
                nk[j] = ctx->relocations.thunk_redirect_keys[i];
                nv[j] = ctx->relocations.thunk_redirect_values[i];
            }
        ctx->relocations.thunk_redirect_keys = nk;
        ctx->relocations.thunk_redirect_values = nv;
        ctx->relocations.thunk_redirect_mask = nm;
    }
    ctx->inputs.sections.v[isec].thunked = true;
    uint64_t k = static_cast<uint64_t>(isec) << 32 | ri;
    uint32_t j = static_cast<uint32_t>(k * 0x9E3779B97F4A7C15ULL >> 32) &
                 ctx->relocations.thunk_redirect_mask;
    while (ctx->relocations.thunk_redirect_keys[j] != UINT64_MAX &&
           ctx->relocations.thunk_redirect_keys[j] != k)
        j = (j + 1) & ctx->relocations.thunk_redirect_mask;
    if (ctx->relocations.thunk_redirect_keys[j] == UINT64_MAX)
        ctx->relocations.thunk_redirect_count++;
    ctx->relocations.thunk_redirect_keys[j] = k;
    ctx->relocations.thunk_redirect_values[j] = th;
}
VPRIV uint32_t a64_ld_thunk_relocation_find(ld::Context *ctx, uint32_t isec,
                                            uint32_t ri)
{
    if (!ctx->relocations.thunk_redirect_keys)
        return LD_NONE;
    uint64_t k = static_cast<uint64_t>(isec) << 32 | ri;
    uint32_t j = static_cast<uint32_t>(k * 0x9E3779B97F4A7C15ULL >> 32) &
                 ctx->relocations.thunk_redirect_mask;
    while (ctx->relocations.thunk_redirect_keys[j] != UINT64_MAX) {
        if (ctx->relocations.thunk_redirect_keys[j] == k)
            return ctx->relocations.thunk_redirect_values[j];
        j = (j + 1) & ctx->relocations.thunk_redirect_mask;
    }
    return LD_NONE;
}

VPRIV uint64_t a64_ld_thunk_address(ld::Context *ctx, uint32_t t)
{
    ld::a64_ld_thunk *th = &ctx->relocations.thunks.v[t];
    return ld::input_section_address(ctx, th->thunk_section, th->offset);
}
VPRIV uint64_t a64_ld_thunk_destination(ld::Context *ctx, uint32_t t)
{
    ld::a64_ld_thunk *th = &ctx->relocations.thunks.v[t];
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
