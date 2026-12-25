/* Loading all inputs, allocating their sections, and setting up and freeing the global table. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

VPRIV void inputs_load(ld::Context *ctx)
{
    bool lazy = false;
    ld::InputVector ex = {.v = nullptr};
    for (uint32_t i = 0; i < ctx->options.inputs.n; i++)
        ld::input_expand(ctx, &ex, ctx->options.inputs.v[i], 0);
    ctx->options.inputs.v = ex.v;
    ctx->options.inputs.n = ex.n;
    ctx->options.inputs.cap = ex.cap;

    for (const auto &input : ctx->options.inputs)
        if (!input.whole) {
            const char *p = input.path;
            size_t l = strlen(p);

            lazy |= l > 2 && !strcmp(p + l - 2, ".a");
        }
    for (uint32_t i = 0; i < ctx->options.inputs.n; i++) {
        const char *p = ctx->options.inputs.v[i].path;
        size_t n = ctx->options.inputs.v[i].size;
        const uint8_t *b = ctx->options.inputs.v[i].buf;
        if (n >= sizeof(ld::ElfFileHeader) && !memcmp(b, "\177ELF\2\1", 6) &&
            (reinterpret_cast<const ld::ElfFileHeader *>(b))->e_type == 3 &&
            !ctx->options.relocatable) {
            if (ctx->options.inputs.v[i].static_only) {
                ld::error_report(
                    ctx, "attempted static link of dynamic object %s", p);
                continue;
            }
            uint32_t before = ctx->dso.dsos.n;
            ld::dso_add(ctx, p, b, n, ctx->options.inputs.v[i].as_needed);
            if (lazy && ctx->dso.dsos.n > before)
                VVEC_PUSH(ctx->inputs.pending,
                          (VCC_LITERAL(ld::PendingMember,
                                       .file_bytes =
                                           (const uint8_t *)(uintptr_t)before,
                                       .size = SIZE_MAX)),
                          ld::region_alloc);
            continue;
        }
        if (common::archive_format_detect(b, n) != common::VarchiveFormatNone) {
            if (lazy && !ctx->options.inputs.v[i].whole) {
                uint32_t before = ctx->inputs.pending.n,
                         c0 = ctx->inputs.lazy_candidates.n;

                ld::archive_add(ctx, p, b, n);
                for (uint32_t k = before; k < ctx->inputs.pending.n; k++) {
                    VVEC_PUSH(ctx->inputs.lazy_candidates,
                              ctx->inputs.pending.v[k], ld::region_alloc);
                    VVEC_PUSH(ctx->inputs.lazy_taken, 0, ld::region_alloc);
                }
                ctx->inputs.pending.n = before;
                /* an input marker: the archive's members are read here */
                VVEC_PUSH(ctx->inputs.pending,
                          (VCC_LITERAL(ld::PendingMember, .path = NULL,
                                       .file_bytes =
                                           (const uint8_t *)(uintptr_t)
                                               ctx->inputs.lazy_candidates.n,
                                       .size = c0)),
                          ld::region_alloc);
                continue;
            }
            ld::archive_add(ctx, p, b, n);
            continue;
        }
        VVEC_PUSH(ctx->inputs.pending,
                  (VCC_LITERAL(ld::PendingMember, .path = p, .file_bytes = b,
                               .size = n)),
                  ld::region_alloc);
    }
    if (lazy) {
        for (uint32_t i = 0; i < ctx->inputs.pending.n; i++)
            if (ctx->inputs.pending.v[i].path)
                ld::lazy_object_add(ctx, ctx->inputs.pending.v[i]);
            else if (ctx->inputs.pending.v[i].size == SIZE_MAX)
                ld::lazy_dso_add(
                    ctx, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                             ctx->inputs.pending.v[i].file_bytes)));
            else
                ld::lazy_archive_process(
                    ctx, static_cast<uint32_t>(ctx->inputs.pending.v[i].size),
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                        ctx->inputs.pending.v[i].file_bytes)));
        ctx->inputs.pending = ctx->inputs.lazy_order;
    }
    for (const auto &entry : ctx->inputs.pending) {
        auto *o =
            static_cast<ld::Object *>(ld::region_alloc(sizeof(ld::Object)));
        o->path = entry.path;
        o->file_bytes = entry.file_bytes;
        o->size = entry.size;
        o->index = ctx->inputs.objects.n;
        VVEC_PUSH(ctx->inputs.objects, o, ld::region_alloc);
    }
    ld::parallel_for(ctx->inputs.objects.n, ld::object_parse, ctx);
    if (!ctx->options.max_page_size) {
        if (ctx->inputs.x86) {
            ctx->options.max_page_size = 4096;
        } else {
            ctx->options.max_page_size = 65536;
        }
    }
}

VPRIV void input_sections_alloc(ld::Context *ctx, uint32_t from)
{
    uint32_t total = ctx->inputs.sections.n;
    for (uint32_t i = from; i < ctx->inputs.objects.n; i++) {
        ctx->inputs.objects.v[i]->first_input_section = total;
        total += ctx->inputs.objects.v[i]->section_header_count;
    }
    if (total > ctx->inputs.sections.cap) {
        uint32_t nc = 0;
        if (ctx->inputs.sections.cap) {
            nc = ctx->inputs.sections.cap;
        } else {
            nc = 1024;
        }
        while (nc < total + 1024)
            nc *= 2;
        auto *nv = static_cast<ld::InputSection *>(ld::region_alloc(
            static_cast<size_t>(nc) * sizeof(ld::InputSection)));
        if (ctx->inputs.sections.n)
            memcpy(nv, ctx->inputs.sections.v,
                   ctx->inputs.sections.n * sizeof(ld::InputSection));
        ctx->inputs.sections.v = nv;
        ctx->inputs.sections.cap = nc;
    }
    memset(&ctx->inputs.sections.v[ctx->inputs.sections.n], 0,
           static_cast<size_t>(total - ctx->inputs.sections.n) *
               sizeof(ld::InputSection));
    ctx->inputs.sections.n = total;
}

VPRIV void global_table_init(ld::Context *ctx)
{
    uint64_t total = 1024;
    for (auto *object : ctx->inputs.objects)
        if (object->symbol_count > object->first_global_index)
            total += object->symbol_count - object->first_global_index;
    uint32_t cap = 4096;
    while (cap < total * 2 + 4096)
        cap *= 2;
    ctx->symbols.slot_mask = cap - 1;
    ctx->symbols.slot_names =
        static_cast<std::atomic<const char *> *>(ld::region_large_alloc(
            static_cast<size_t>(cap) * sizeof(*ctx->symbols.slot_names)));
    ctx->symbols.slot_words =
        static_cast<std::atomic<uint64_t> *>(ld::region_large_alloc(
            static_cast<size_t>(cap) * sizeof(*ctx->symbols.slot_words)));
    ctx->symbols.names = static_cast<const char **>(ld::region_large_alloc(
        static_cast<size_t>(cap) * sizeof(*ctx->symbols.names)));
    ctx->symbols.globals =
        static_cast<ld::GlobalSymbol *>(ld::region_large_alloc(
            static_cast<size_t>(cap) * sizeof(ld::GlobalSymbol)));
    std::atomic_store(&ctx->symbols.count, 0);
}

VPRIV void global_table_free(ld::Context *ctx)
{
    ld::region_unmap(static_cast<void *>(ctx->symbols.slot_names),
                     static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                         sizeof(*ctx->symbols.slot_names));
    ld::region_unmap(static_cast<void *>(ctx->symbols.slot_words),
                     static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                         sizeof(*ctx->symbols.slot_words));
    ld::region_unmap(ctx->symbols.names,
                     static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                         sizeof(*ctx->symbols.names));
    ld::region_unmap(ctx->symbols.globals,
                     static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                         sizeof(ld::GlobalSymbol));
    ctx->symbols.slot_names = nullptr;
}

} // namespace ld
