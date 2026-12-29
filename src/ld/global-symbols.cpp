/* The global symbol table: a lock-free open-addressing hash of names to ld_global_symbol records, resolved by atomic minimum on a priority key. */
module;

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- global symbols ---------------- */

uint32_t visibility_rank(uint8_t v)
{
    switch (v & 3) {
    case ld::StvInternal:
        return 0;
    case ld::StvHidden:
        return 1;
    case ld::StvProtected:
        return 2;
    default:
        return 3;
    }
}
uint8_t visibility_from_rank(uint32_t r)
{
    static std::array<const uint8_t, 4> m = {ld::StvInternal, ld::StvHidden,
                                             ld::StvProtected, ld::StvDefault};
    return m[r];
}

/*
 * Slots live in zeroed mmap memory, so "unset" must be 0: keys are stored
 * complemented and combined with atomic max, which is a min on the key.
 */
void atomic_u64_min(std::atomic<uint64_t> *p, uint64_t v)
{
    v = ~v;
    uint64_t cur = std::atomic_load_explicit(p, std::memory_order_relaxed);
    while (v > cur && !std::atomic_compare_exchange_weak(p, &cur, v))
        ;
}
void atomic_u8_min(std::atomic<uint8_t> *p, uint8_t v)
{
    v = static_cast<uint8_t>(~v);
    uint8_t cur = std::atomic_load_explicit(p, std::memory_order_relaxed);
    while (v > cur && !std::atomic_compare_exchange_weak(p, &cur, v))
        ;
}

/*
 * Id of name, inserting if needed (lock-free).  The open-addressing slots
 * hold only the name and a published word (hash << 32 | id + 1); symbol
 * state lives in a dense array indexed by id, so the ~12k globals touch
 * ~1 MB instead of a sparse 100-byte-per-slot table.  Ids depend on thread
 * timing; nothing orders by them.
 */
uint32_t global_name_intern(ld::Context *ctx, const char *name)
{
    size_t n = strlen(name);
    uint32_t h = ld::name_hash(name, n);
    for (uint32_t i = h & ctx->symbols.slot_mask;;
         i = (i + 1) & ctx->symbols.slot_mask) {
        const char *cur = std::atomic_load_explicit(&ctx->symbols.slot_names[i],
                                                    std::memory_order_acquire);
        if (!cur) {
            if (std::atomic_compare_exchange_strong(&ctx->symbols.slot_names[i],
                                                    &cur, name)) {
                uint32_t d = std::atomic_fetch_add_explicit(
                    &ctx->symbols.count, 1, std::memory_order_relaxed);
                ctx->symbols.names[d] = name;
                std::atomic_store_explicit(&ctx->symbols.slot_words[i],
                                           static_cast<uint64_t>(h) << 32 |
                                               (d + 1),
                                           std::memory_order_release);
                return d;
            }
        }
        uint64_t w = std::atomic_load_explicit(&ctx->symbols.slot_words[i],
                                               std::memory_order_acquire);
        if (w && static_cast<uint32_t>(w >> 32) != h)
            continue;
        if (cur == name || !strcmp(cur, name)) {
            while (!w) {
                port::thread_yield();
                w = std::atomic_load_explicit(&ctx->symbols.slot_words[i],
                                              std::memory_order_acquire);
            }
            return static_cast<uint32_t>(w) - 1;
        }
    }
}
/* .symver f, name@@V: the default version is what `name` alone names, as lld's
   SymbolTable::insert (with -r the names go to the output as they are) */
const char *resolved_name(const ld::Context *ctx, const char *name)
{
    const char *version = strchr(name, '@');
    if (!version) [[likely]]
        return name;
    if (version[1] != '@' || version == name || ctx->options.relocatable)
        return name;
    auto length = static_cast<size_t>(version - name);
    char *stem = static_cast<char *>(ld::region_alloc(length + 1));
    memcpy(stem, name, length);
    return stem;
}

uint32_t global_name_find(ld::Context *ctx, const char *name)
{
    size_t n = strlen(name);
    uint32_t h = ld::name_hash(name, n);
    for (uint32_t i = h & ctx->symbols.slot_mask;;
         i = (i + 1) & ctx->symbols.slot_mask) {
        const char *cur = std::atomic_load(&ctx->symbols.slot_names[i]);
        if (!cur)
            return LD_NONE;
        uint64_t w = std::atomic_load(&ctx->symbols.slot_words[i]);
        if (static_cast<uint32_t>(w >> 32) == h && !strcmp(cur, name))
            return static_cast<uint32_t>(w) - 1;
    }
}

} // namespace ld

} // extern "C++"
