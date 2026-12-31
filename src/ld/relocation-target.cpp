/* Where a relocation points: the target symbol or section, merge-aware, before and after final addresses. */
module;

#include <optional>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- relocation targets ---------------- */

void relocation_target_find(ld::Context *ctx, const ld::Object *o,
                            uint32_t symidx, int64_t addend,
                            ld::RelocationTarget *t)
{
    t->is_undefined = t->discarded = false;
    if (symidx >= o->first_global_index) {
        uint32_t g = o->global_slots[symidx - o->first_global_index];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        t->key = g;
        t->is_global = true;
        if (s->state == ld::LdSymbolStateUndefined || s->demoted) {
            t->is_undefined = true;
            t->is_absolute = true;
            t->symbol_address = 0;
            t->address = static_cast<uint64_t>(addend);
            return;
        }
        t->is_absolute = ld::global_symbol_is_absolute(ctx, g);
        t->symbol_address = ld::global_symbol_address(ctx, g);
        if (s->state == ld::LdSymbolStateObject &&
            s->input_section != LD_NONE) {
            ld::InputSection *is = &ctx->inputs.sections[s->input_section];
            if (is->kind == ld::LdSectionKindMergeInput) {
                t->address = ld::input_section_address(
                    ctx, s->input_section,
                    s->value + static_cast<uint64_t>(addend));
                /* non-section symbol: piece of value, then + addend */
                t->address =
                    ld::input_section_address(ctx, s->input_section, s->value) +
                    static_cast<uint64_t>(addend);
                return;
            }
        }
        t->address = t->symbol_address + static_cast<uint64_t>(addend);
        return;
    }
    const ld::ElfSymbol *y = &o->symbols[symidx];
    t->key = symidx;
    t->is_global = false;
    if (y->st_shndx == ld::ShnAbs) {
        t->is_absolute = true;
        t->symbol_address = y->st_value;
        t->address = t->symbol_address + static_cast<uint64_t>(addend);
        return;
    }
    if (!ld::symbol_is_in_section(y)) {
        t->is_undefined = true;
        t->is_absolute = true;
        t->symbol_address = 0;
        t->address = static_cast<uint64_t>(addend);
        return;
    }
    uint32_t sec = o->first_input_section + ld::symbol_section(o, y);
    ld::InputSection *is = &ctx->inputs.sections[sec];
    t->is_absolute = false;
    uint32_t os = ld::input_section_output_section(ctx, sec);
    if (is->eh_frame_start) { /* the start of the records that replaced it */
        t->symbol_address =
            ld::input_section_address(ctx, is->eh_frame_start - 1, 0);
        t->address = t->symbol_address + static_cast<uint64_t>(addend);
        return;
    }
    if (is->kind == ld::LdSectionKindNone || os == LD_OUTPUT_SECTION_DISCARD ||
        os == LD_NONE) {
        t->discarded = true;
        t->symbol_address = 0;
        t->address = static_cast<uint64_t>(addend);
        return;
    }
    if ((y->st_info & 15) == ld::SttSection) {
        t->symbol_address = ld::input_section_address(ctx, sec, 0);
        t->address =
            ld::input_section_address(ctx, sec, static_cast<uint64_t>(addend));
        if (is->kind != ld::LdSectionKindMergeInput)
            t->address = t->symbol_address + static_cast<uint64_t>(addend);
        return;
    }
    t->symbol_address = ld::input_section_address(ctx, sec, y->st_value);
    t->address = t->symbol_address + static_cast<uint64_t>(addend);
}

/* code or data that needs what a dropped COMDAT member or /DISCARD/ had: an error, as lld's */
void discarded_reference_check(ld::Context *ctx, const ld::InputSection *is,
                               const ld::ElfRela &rela,
                               const ld::RelocationTarget &t)
{
    if (!(is->flags & ld::ShfAlloc))
        return;
    const ld::Object *o = ctx->inputs.objects[is->object];
    uint32_t symbol = rela.r_info >> 32;
    if (symbol >= o->first_global_index) {
        uint32_t g = o->global_slots[symbol - o->first_global_index];
        const ld::GlobalSymbol &global = ctx->symbols.globals[g];
        if (global.demoted) {
            ld::error_report(
                ctx,
                "relocation refers to a symbol in a discarded section: %s\n>>> "
                "defined in %s\n>>> referenced by %s",
                ld::global_name(ctx, g),
                ctx->inputs.objects[global.object]->path, o->path);
            return;
        }
    }
    if (t.discarded)
        ld::error_report(
            ctx, "%s:(%s+0x%llx): relocation refers to a discarded section",
            o->path, is->name, static_cast<unsigned long long>(rela.r_offset));
}

/* lld's tombstones: what an address in debug information is when the code or data
   it refers to was dropped, without the addend, so that no debugger takes it for
   something at a low address.  A 0 would end the lists of .debug_loc and
   .debug_ranges */
std::optional<uint64_t> dropped_target_value(const ld::InputSection *is,
                                             const ld::RelocationTarget &t)
{
    if ((is->flags & ld::ShfAlloc) || !(t.discarded || t.is_undefined) ||
        strncmp(is->name, ".debug", 6) != 0)
        return std::nullopt;
    if (!strcmp(is->name, ".debug_loc") || !strcmp(is->name, ".debug_ranges"))
        return 1;
    if (!strcmp(is->name, ".debug_names"))
        return UINT64_MAX;
    return 0;
}

/*
 * Final addresses, once layout is done: ld_relocation_target_find() for the copy pass
 * from per-symbol and per-section values computed once (fin_*), falling
 * back to ld_relocation_target_find() for undefined, discarded and merge-piece targets.
 */

static void input_section_final_address_set(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::InputSection *is = &ctx->inputs.sections[i];
    uint32_t os =
        ld::input_section_output_section(ctx, static_cast<uint32_t>(i));
    if (is->eh_frame_start) {
        ctx->relocations.final_section_addresses[i] =
            ld::input_section_address(ctx, is->eh_frame_start - 1, 0);
    } else if (is->kind == ld::LdSectionKindNone ||
               is->kind == ld::LdSectionKindMergeInput || os == LD_NONE ||
               os == LD_OUTPUT_SECTION_DISCARD) {
        ctx->relocations.final_section_addresses[i] = UINT64_MAX;
    } else {
        ctx->relocations.final_section_addresses[i] =
            ctx->script.sections[os].address + is->offset;
    }
}
static void global_symbol_final_address_set(void *arg, size_t g)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    s->is_undefined = s->state == ld::LdSymbolStateUndefined || s->demoted;
    if (!s->is_undefined) {
        s->is_absolute =
            ld::global_symbol_is_absolute(ctx, static_cast<uint32_t>(g));
        s->final_address =
            ld::global_symbol_address(ctx, static_cast<uint32_t>(g));
    }
}
void final_addresses_compute(ld::Context *ctx)
{
    ctx->relocations.final_section_addresses = static_cast<uint64_t *>(
        ld::region_alloc(static_cast<size_t>(ctx->inputs.sections.size()) *
                         sizeof(uint64_t)));
    ld::parallel_for(ctx->inputs.sections.size(),
                     ld::input_section_final_address_set, ctx);
    ld::parallel_for(std::atomic_load(&ctx->symbols.count),
                     ld::global_symbol_final_address_set, ctx);
}

} // namespace ld

} // extern "C++"
