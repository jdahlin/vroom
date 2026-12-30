/* Finding out whether any relocation needs a GOT slot. */
module;

#include <atomic>
#include <stddef.h>
#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- the final link ---------------- */

static void got_find(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    const ld::InputSection *is = &ctx->inputs.sections[i];
    if (is->kind == ld::LdSectionKindNone ||
        std::atomic_load_explicit(&ctx->relocations.got_seen,
                                  std::memory_order_relaxed))
        return;
    for (const auto &rela : is->rela_range()) {
        auto t = static_cast<uint32_t>(rela.r_info);
        bool needed =
            t == ld::RAarch64AdrGotPage || t == ld::RAarch64Ld64GotLo12Nc;
        if (a64_ld_tls_access(t) != TlsAccess::None)
            needed = ctx->dyn.shlib ||
                     ld::dyn_imported(ctx, ctx->inputs.objects[is->object],
                                      rela.r_info >> 32);
        if (needed) {
            std::atomic_store(&ctx->relocations.got_seen, true);
            return;
        }
    }
}
bool got_is_needed(ld::Context *ctx)
{
    std::atomic_store(&ctx->relocations.got_seen, false);
    if (!ctx->options.relocatable)
        ld::parallel_for(ctx->inputs.sections.size(),
                         ctx->inputs.x86 ? ld::x64_ld_got_find : ld::got_find,
                         ctx);
    return std::atomic_load(&ctx->relocations.got_seen);
}

} // namespace ld

} // extern "C++"
