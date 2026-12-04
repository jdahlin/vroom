/* Finding out whether any relocation needs a GOT slot. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- the final link ---------------- */

static void got_find(void *arg, size_t i)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    const ld::InputSection *is = &ctx->inputs.sections.v[i];
    if (is->kind == ld::LD_SECTION_KIND_NONE ||
        std::atomic_load_explicit(&ctx->relocations.got_seen,
                                  std::memory_order_relaxed))
        return;
    for (auto &rela : is->rela_range()) {
        uint32_t t = static_cast<uint32_t>(rela.r_info);
        if (t == ld::R_AARCH64_ADR_GOT_PAGE ||
            t == ld::R_AARCH64_LD64_GOT_LO12_NC) {
            std::atomic_store(&ctx->relocations.got_seen, true);
            return;
        }
    }
}
VPRIV bool got_is_needed(ld::Context *ctx)
{
    std::atomic_store(&ctx->relocations.got_seen, false);
    if (!ctx->options.relocatable)
        ld::parallel_for(ctx->inputs.sections.n,
                         ctx->inputs.x86 ? ld::x64_ld_got_find : ld::got_find,
                         ctx);
    return std::atomic_load(&ctx->relocations.got_seen);
}

} // namespace ld
