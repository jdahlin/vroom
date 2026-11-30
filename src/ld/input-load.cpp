/* Loading all inputs, allocating their sections, and setting up and freeing the global table. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

VPRIV void ld_inputs_load(struct ld_context *ctx)
{
    bool lazy = false;
    ld_input_vector ex = {nullptr};
    for (uint32_t i = 0; i < ctx->options.inputs.n; i++)
        ld_input_expand(ctx, &ex, ctx->options.inputs.v[i], 0);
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
        if (n >= sizeof(elf_file_header) && !memcmp(b, "\177ELF\2\1", 6) &&
            (reinterpret_cast<const elf_file_header *>(b))->e_type == 3 &&
            !ctx->options.relocatable) {
            uint32_t before = ctx->dso.dsos.n;
            ld_dso_add(ctx, p, b, n, ctx->options.inputs.v[i].as_needed);
            if (lazy && ctx->dso.dsos.n > before)
                VVEC_PUSH(ctx->inputs.pending,
                          (VCC_LITERAL(ld_pending_member,
                                       .file_bytes =
                                           (const uint8_t *)(uintptr_t)before,
                                       .size = SIZE_MAX)),
                          ld_region_alloc);
            continue;
        }
        if (varchive_format_detect(b, n) != VARCHIVE_FORMAT_NONE) {
            if (lazy && !ctx->options.inputs.v[i].whole) {
                uint32_t before = ctx->inputs.pending.n,
                         c0 = ctx->inputs.lazy_candidates.n;

                ld_archive_add(ctx, p, b, n);
                for (uint32_t k = before; k < ctx->inputs.pending.n; k++) {
                    VVEC_PUSH(ctx->inputs.lazy_candidates,
                              ctx->inputs.pending.v[k], ld_region_alloc);
                    VVEC_PUSH(ctx->inputs.lazy_taken, 0, ld_region_alloc);
                }
                ctx->inputs.pending.n = before;
                /* an input marker: the archive's members are read here */
                VVEC_PUSH(ctx->inputs.pending,
                          (VCC_LITERAL(ld_pending_member, .path = NULL,
                                       .file_bytes =
                                           (const uint8_t *)(uintptr_t)
                                               ctx->inputs.lazy_candidates.n,
                                       .size = c0)),
                          ld_region_alloc);
                continue;
            }
            ld_archive_add(ctx, p, b, n);
            continue;
        }
        VVEC_PUSH(ctx->inputs.pending,
                  (VCC_LITERAL(ld_pending_member, .path = p, .file_bytes = b,
                               .size = n)),
                  ld_region_alloc);
    }
    if (lazy) {
        for (uint32_t i = 0; i < ctx->inputs.pending.n; i++)
            if (ctx->inputs.pending.v[i].path)
                ld_lazy_object_add(ctx, ctx->inputs.pending.v[i]);
            else if (ctx->inputs.pending.v[i].size == SIZE_MAX)
                ld_lazy_dso_add(
                    ctx, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                             ctx->inputs.pending.v[i].file_bytes)));
            else
                ld_lazy_archive_process(
                    ctx, static_cast<uint32_t>(ctx->inputs.pending.v[i].size),
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                        ctx->inputs.pending.v[i].file_bytes)));
        ctx->inputs.pending = ctx->inputs.lazy_order;
    }
    for (const auto &entry : ctx->inputs.pending) {
        ld_object *o = static_cast<ld_object *>(ld_region_alloc(sizeof *o));
        o->path = entry.path;
        o->file_bytes = entry.file_bytes;
        o->size = entry.size;
        o->index = ctx->inputs.objects.n;
        VVEC_PUSH(ctx->inputs.objects, o, ld_region_alloc);
    }
    ld_parallel_for(ctx->inputs.objects.n, ld_object_parse, ctx);
    if (!ctx->options.max_page_size)
        ctx->options.max_page_size = ctx->inputs.x86 ? 4096 : 65536;
}

VPRIV void ld_input_sections_alloc(struct ld_context *ctx, uint32_t from)
{
    uint32_t total = ctx->inputs.sections.n;
    for (uint32_t i = from; i < ctx->inputs.objects.n; i++) {
        ctx->inputs.objects.v[i]->first_input_section = total;
        total += ctx->inputs.objects.v[i]->section_header_count;
    }
    if (total > ctx->inputs.sections.cap) {
        uint32_t nc =
            ctx->inputs.sections.cap ? ctx->inputs.sections.cap : 1024;
        while (nc < total + 1024)
            nc *= 2;
        ld_input_section *nv = static_cast<ld_input_section *>(ld_region_alloc(
            static_cast<size_t>(nc) * sizeof(ld_input_section)));
        if (ctx->inputs.sections.n)
            memcpy(nv, ctx->inputs.sections.v,
                   ctx->inputs.sections.n * sizeof(ld_input_section));
        ctx->inputs.sections.v = nv;
        ctx->inputs.sections.cap = nc;
    }
    memset(&ctx->inputs.sections.v[ctx->inputs.sections.n], 0,
           static_cast<size_t>(total - ctx->inputs.sections.n) *
               sizeof(ld_input_section));
    ctx->inputs.sections.n = total;
}

VPRIV void ld_global_table_init(struct ld_context *ctx)
{
    uint64_t total = 1024;
    for (auto object : ctx->inputs.objects)
        if (object->symbol_count > object->first_global_index)
            total += object->symbol_count - object->first_global_index;
    uint32_t cap = 4096;
    while (cap < total * 2 + 4096)
        cap *= 2;
    ctx->symbols.slot_mask = cap - 1;
    ctx->symbols.slot_names =
        static_cast<_Atomic(const char *) *>(ld_region_large_alloc(
            static_cast<size_t>(cap) * sizeof(*ctx->symbols.slot_names)));
    ctx->symbols.slot_words =
        static_cast<_Atomic(uint64_t) *>(ld_region_large_alloc(
            static_cast<size_t>(cap) * sizeof(*ctx->symbols.slot_words)));
    ctx->symbols.names = static_cast<const char **>(ld_region_large_alloc(
        static_cast<size_t>(cap) * sizeof(*ctx->symbols.names)));
    ctx->symbols.globals =
        static_cast<ld_global_symbol *>(ld_region_large_alloc(
            static_cast<size_t>(cap) * sizeof(ld_global_symbol)));
    atomic_store(&ctx->symbols.count, 0);
}

VPRIV void ld_global_table_free(struct ld_context *ctx)
{
    ld_region_unmap(static_cast<void *>(ctx->symbols.slot_names),
                    static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                        sizeof(*ctx->symbols.slot_names));
    ld_region_unmap(static_cast<void *>(ctx->symbols.slot_words),
                    static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                        sizeof(*ctx->symbols.slot_words));
    ld_region_unmap(ctx->symbols.names,
                    static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                        sizeof(*ctx->symbols.names));
    ld_region_unmap(ctx->symbols.globals,
                    static_cast<size_t>(ctx->symbols.slot_mask + 1) *
                        sizeof(ld_global_symbol));
    ctx->symbols.slot_names = nullptr;
}
