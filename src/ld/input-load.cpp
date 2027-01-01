/* Loading all inputs, allocating their sections, and setting up and freeing the global table. */
module;

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

void inputs_load(ld::Context *ctx)
{
    bool lazy = false;
    ld::InputVector ex;
    for (uint32_t i = 0; i < ctx->options.inputs.size(); i++)
        ld::input_expand(ctx, &ex, ctx->options.inputs[i], 0);
    ctx->options.inputs = ex;
    ld::binary_inputs_wrap(ctx);

    for (const auto &input : ctx->options.inputs)
        if (!input.whole && !input.binary) {
            const char *p = input.path;
            size_t l = strlen(p);

            lazy |= l > 2 && !strcmp(p + l - 2, ".a");
        }
    for (uint32_t i = 0; i < ctx->options.inputs.size(); i++) {
        const char *p = ctx->options.inputs[i].path;
        size_t n = ctx->options.inputs[i].size;
        const uint8_t *b = ctx->options.inputs[i].buf;
        if (n >= sizeof(ld::ElfFileHeader) && !memcmp(b, "\177ELF\2\1", 6) &&
            (reinterpret_cast<const ld::ElfFileHeader *>(b))->e_type == 3 &&
            !ctx->options.relocatable) {
            if (ctx->options.inputs[i].static_only) {
                ld::error_report(
                    ctx, "attempted static link of dynamic object %s", p);
                continue;
            }
            uint32_t before = ctx->dso.dsos.size();
            ld::dso_add(ctx, p, b, n, ctx->options.inputs[i].as_needed);
            if (lazy && ctx->dso.dsos.size() > before)
                ctx->inputs.pending.push_back(VCC_LITERAL(
                    ld::PendingMember,
                    .file_bytes = (const uint8_t *)(uintptr_t)before,
                    .size = SIZE_MAX));
            continue;
        }
        if (common::archive_format_detect(b, n) !=
            common::ArchiveFormat::None) {
            if (lazy && !ctx->options.inputs[i].whole) {
                uint32_t before = ctx->inputs.pending.size(),
                         c0 = ctx->inputs.lazy_candidates.size();

                ld::archive_add(ctx, p, b, n);
                ld::pending_number(ctx, i, before);
                for (uint32_t k = before; k < ctx->inputs.pending.size(); k++) {
                    ctx->inputs.lazy_candidates.push_back(
                        ctx->inputs.pending[k]);
                    ctx->inputs.lazy_taken.push_back(0);
                }
                ctx->inputs.pending.resize(before);
                /* an input marker: the archive's members are read here */
                ctx->inputs.pending.push_back(VCC_LITERAL(
                    ld::PendingMember, .path = NULL,
                    .file_bytes = (const uint8_t *)(uintptr_t)
                                      ctx->inputs.lazy_candidates.size(),
                    .size = c0));
                continue;
            }
            const uint32_t before = ctx->inputs.pending.size();
            ld::archive_add(ctx, p, b, n);
            ld::pending_number(ctx, i, before);
            continue;
        }
        ctx->inputs.pending.push_back(VCC_LITERAL(ld::PendingMember, .path = p,
                                                  .file_bytes = b, .size = n));
        ld::pending_number(ctx, i, ctx->inputs.pending.size() - 1);
    }
    if (lazy) {
        for (uint32_t i = 0; i < ctx->inputs.pending.size(); i++)
            if (ctx->inputs.pending[i].path)
                ld::lazy_object_add(ctx, ctx->inputs.pending[i]);
            else if (ctx->inputs.pending[i].size == SIZE_MAX)
                ld::lazy_dso_add(
                    ctx, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                             ctx->inputs.pending[i].file_bytes)));
            else
                ld::lazy_archive_process(
                    ctx, static_cast<uint32_t>(ctx->inputs.pending[i].size),
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                        ctx->inputs.pending[i].file_bytes)));
        ld::wrapped_symbols_extract(ctx);
        ctx->inputs.pending = ctx->inputs.lazy_order;
    }
    for (const auto &entry : ctx->inputs.pending) {
        auto *o =
            static_cast<ld::Object *>(ld::region_alloc(sizeof(ld::Object)));
        o->path = entry.path;
        o->archive = entry.archive;
        o->file_bytes = entry.file_bytes;
        o->size = entry.size;
        o->ordinal = entry.ordinal;
        o->is_made = entry.is_made;
        o->index = ctx->inputs.objects.size();
        ctx->inputs.objects.push_back(o);
    }
    ld::parallel_for(ctx->inputs.objects.size(), ld::object_parse, ctx);
    if (!ctx->options.max_page_size) {
        if (ctx->inputs.x86) {
            ctx->options.max_page_size = 4096;
        } else {
            ctx->options.max_page_size = 65536;
        }
    }
}

void input_sections_alloc(ld::Context *ctx, uint32_t from)
{
    uint32_t total = ctx->inputs.sections.size();
    for (uint32_t i = from; i < ctx->inputs.objects.size(); i++) {
        ctx->inputs.objects[i]->first_input_section = total;
        total += ctx->inputs.objects[i]->section_header_count;
    }
    if (total > ctx->inputs.sections.capacity())
        ctx->inputs.sections.reserve(size_t{total} + 1024);
    ctx->inputs.sections.resize(total);
}

void global_table_init(ld::Context *ctx)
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

void global_table_free(ld::Context *ctx)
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

} // extern "C++"
