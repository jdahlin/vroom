/* The second half of the symbol table: sizing, layout of globals and locals, and filling it in parallel. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/bytes.h"
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- symbol table ---------------- */

static void global_symbol_record_store(ld::Context *ctx, ld::ElfSymbol *d,
                                       uint64_t stroff, uint32_t g, bool local)
{
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    uint8_t bind = 0;
    if (local) {
        bind = ld::StbLocal;
    } else {
        bind = s->binding;
    }
    uint16_t shndx = 0;
    uint64_t val = 0, size = s->size;
    if (s->state == ld::LdSymbolStateScript) {
        if (s->expression_value.kind == ld::LdValueKindAbsolute) {
            shndx = ld::ShnAbs;
        } else if (s->expression_value.kind == ld::LdValueKindOutputSection) {
            shndx = static_cast<uint16_t>(ld::output_section_header_index(
                ctx, s->expression_value.index));
        } else {
            shndx = ld::symbol_section_index_of_input_section(
                ctx, s->expression_value.index);
        }
        val = ld::global_symbol_address(ctx, g);
        size = 0;
    } else if (s->state == ld::LdSymbolStateObject && !s->demoted) {
        if (s->input_section == LD_NONE) {
            shndx = ld::ShnAbs;
        } else {
            shndx = ld::symbol_section_index_of_input_section(ctx,
                                                              s->input_section);
        }
        val = ld::symbol_table_value(ctx, s->type,
                                     ld::global_symbol_address(ctx, g));
    } else {
        shndx = ld::ShnUndef;
        val = 0;
        size = 0;
    }
    uint64_t so = stroff;
    ld::symbol_record_store(d, ctx->symbol_table.strtab, &so,
                            ld::global_name(ctx, g),
                            static_cast<uint8_t>(bind << 4 | s->type),
                            s->visibility, shndx, val, size);
}

static void local_symbols_write(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects[i];
    if (!o->file_bytes || !o->kept_local_count)
        return;
    ld::ElfSymbol *d =
        common::object_at<ld::ElfSymbol>(ctx->symbol_table.symtab) +
        o->first_local_output_index;
    uint64_t so = o->string_offset;
    for (const auto &kept_local :
         common::vspan(o->kept_locals, o->kept_local_count)) {
        const ld::ElfSymbol *y = &o->symbols[kept_local[0]];
        uint32_t l = kept_local[1];
        uint16_t shndx = 0;
        uint64_t val = 0;
        if (y->st_shndx == ld::ShnAbs) {
            shndx = ld::ShnAbs;
            val = y->st_value;
        } else {
            uint32_t sec = o->first_input_section + ld::symbol_section(o, y);
            shndx = ld::symbol_section_index_of_input_section(ctx, sec);
            val = ld::symbol_table_value(
                ctx, y->st_info & 0xf,
                ld::input_section_address(ctx, sec, y->st_value));
        }
        memcpy(ctx->symbol_table.strtab + so, o->string_table + y->st_name,
               l + 1);
        d->st_name = static_cast<uint32_t>(so);
        so += l + 1;
        d->st_info = y->st_info;
        d->st_other = y->st_other;
        d->st_shndx = shndx;
        d->st_value = val;
        d->st_size = y->st_size;
        d++;
    }
}

static void global_symbols_write(void *arg, size_t c)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    uint32_t b = static_cast<uint32_t>(c * 4096),
             e = b + 4096 < ctx->symbol_table.global_count
                     ? b + 4096
                     : ctx->symbol_table.global_count;
    for (uint32_t i = b; i < e; i++)
        ld::global_symbol_record_store(
            ctx,
            common::object_at<ld::ElfSymbol>(ctx->symbol_table.symtab) +
                ctx->symbol_table.globals[i].index,
            ctx->symbol_table.globals[i].string_offset,
            ctx->symbol_table.globals[i].global_symbol,
            ctx->symbol_table.globals[i].is_local);
}

bool global_symbol_is_in_symbol_table(ld::Context *ctx, uint32_t g)
{
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    /* lld's includeInSymtab: --gc-sections removed its section, and nothing
       kept refers to it */
    if (s->demoted && s->reference_dropped)
        return false;
    /* isUsedInRegularObj: referenced by an object or the script */
    return s->state != ld::LdSymbolStateUndefined ||
           (ld::key_load(&s->first_occurrence) != UINT64_MAX &&
            !s->reference_dropped);
}
bool global_symbol_is_local(ld::Context *ctx, uint32_t g)
{
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    if (s->version == 0 && s->state != ld::LdSymbolStateUndefined &&
        !s->demoted) /* VERSION local: */
        return true;
    return s->visibility == ld::StvHidden || s->visibility == ld::StvInternal;
}

/*
 * lld's order: file locals in file order, each file's group followed by its
 * hidden (now local) globals; then groups of hidden globals whose file had
 * no locals, in order of appearance (every script assignment has its own
 * internal file); then thunk symbols; then the remaining globals in symbol
 * table insertion order.  Strings are appended in the order symbols were
 * added: file locals, all globals, thunk symbols.
 */
void symbol_table_build(ld::Context *ctx)
{
    ld::parallel_for(ctx->inputs.objects.size(), ld::local_symbols_count, ctx);
    /* per-file hidden counts */
    auto *hcount = static_cast<uint32_t *>(
        ld::region_alloc((ctx->inputs.objects.size() + 1) * sizeof(uint32_t)));
    uint32_t nglob = 0, nhid = 0;
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        uint32_t g = ctx->symbols.order[i];
        if (!ld::global_symbol_is_in_symbol_table(ctx, g))
            continue;
        nglob++;
        if (ld::global_symbol_is_local(ctx, g)) {
            nhid++;
            ld::GlobalSymbol *s = &ctx->symbols.globals[g];
            if (s->state == ld::LdSymbolStateObject)
                hcount[s->object]++;
        }
    }
    /* local indices */
    uint64_t idx = 1, str = 1;
    /* --emit-relocs: the output sections' symbols, each at its section's index */
    if (ctx->options.emit_relocations)
        idx += ctx->layout.output_sections.size();
    auto *hnext = static_cast<uint32_t *>(
        ld::region_alloc((ctx->inputs.objects.size() + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < ctx->inputs.objects.size(); i++) {
        ld::Object *o = ctx->inputs.objects[i];
        o->first_local_output_index = static_cast<uint32_t>(idx);
        o->string_offset = str;
        str += o->local_string_bytes;
        idx += o->kept_local_count;
        hnext[i] = static_cast<uint32_t>(idx);
        if (o->kept_local_count)
            idx += hcount[i];
    }
    /* hidden-only groups after all file groups */
    auto *grp_next = static_cast<uint32_t *>(
        ld::region_alloc((ctx->inputs.objects.size() + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < ctx->inputs.objects.size(); i++)
        grp_next[i] = LD_NONE;
    ctx->symbol_table.globals =
        static_cast<ld::GlobalSymbolOutput *>(ld::region_alloc(
            static_cast<size_t>(nglob) * sizeof(ld::GlobalSymbolOutput)));
    ctx->symbol_table.global_count = 0;
    uint64_t gstr = str;
    /* first pass: place hidden symbols */
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        uint32_t g = ctx->symbols.order[i];
        if (!ld::global_symbol_is_in_symbol_table(ctx, g) ||
            !ld::global_symbol_is_local(ctx, g))
            continue;
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        uint32_t at = 0;
        if (s->state == ld::LdSymbolStateObject &&
            ctx->inputs.objects[s->object]->kept_local_count) {
            at = hnext[s->object]++;
        } else if (s->state == ld::LdSymbolStateObject) {
            if (grp_next[s->object] == LD_NONE) {
                grp_next[s->object] = static_cast<uint32_t>(idx);
                idx += hcount[s->object];
            }
            at = grp_next[s->object]++;
        } else {
            at = static_cast<uint32_t>(idx++);
        }
        ctx->symbol_table.globals[ctx->symbol_table.global_count++] =
            VCC_LITERAL(ld::GlobalSymbolOutput, .global_symbol = g, .index = at,
                        .is_local = true);
    }
    /* thunk symbols */
    uint64_t thunk0 = idx;
    idx += 2 * static_cast<uint64_t>(ctx->relocations.thunks.size());
    ctx->symbol_table.local_count = static_cast<uint32_t>(idx);
    /* globals, and string offsets in insertion order */
    uint32_t h = 0;
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        uint32_t g = ctx->symbols.order[i];
        if (!ld::global_symbol_is_in_symbol_table(ctx, g))
            continue;
        uint64_t so = gstr;
        gstr += strlen(ld::global_name(ctx, g)) + 1;
        if (ld::global_symbol_is_local(ctx, g)) {
            ctx->symbol_table.globals[h++].string_offset =
                so; /* same order as the first pass */
            continue;
        }
        ctx->symbol_table.globals[ctx->symbol_table.global_count++] =
            VCC_LITERAL(ld::GlobalSymbolOutput, .global_symbol = g,
                        .index = (uint32_t)(idx++), .string_offset = so);
    }
    ctx->symbol_table.symbol_count = idx;
    for (const auto &global : common::vspan(ctx->symbol_table.globals,
                                            ctx->symbol_table.global_count))
        ctx->symbols.globals[global.global_symbol].output_index = global.index;
    uint64_t tstr = gstr;
    for (const auto &thunk : ctx->relocations.thunks)
        tstr += strlen(thunk.name) + 1 + 3;
    ctx->symbol_table.string_size = tstr;
    ld::InputSection *st = &ctx->inputs.sections[ctx->output.symtab_section],
                     *ss = &ctx->inputs.sections[ctx->output.strtab_section];
    st->size = ctx->symbol_table.symbol_count * sizeof(ld::ElfSymbol);
    ss->size = ctx->symbol_table.string_size;
    ctx->symbol_table.first_thunk_symbol = thunk0;
    ctx->symbol_table.first_thunk_string = gstr;
    (void)nhid;
}

/* .symtab and .strtab are written in place in the output image */
void symbol_table_fill(ld::Context *ctx)
{
    ctx->symbol_table.symtab =
        ctx->output.image +
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.symtab_section)]
            .offset +
        ctx->inputs.sections[ctx->output.symtab_section].offset;
    ctx->symbol_table.strtab =
        ctx->output.image +
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.strtab_section)]
            .offset +
        ctx->inputs.sections[ctx->output.strtab_section].offset;
    if (ctx->options.emit_relocations)
        ld::section_symbols_write(ctx);
    uint64_t so = ctx->symbol_table.first_thunk_string;
    for (uint32_t t = 0; t < ctx->relocations.thunks.size(); t++) {
        ld::A64LdThunk *th = &ctx->relocations.thunks[t];
        ld::ElfSymbol *d = static_cast<ld::ElfSymbol *>(
                               static_cast<void *>(ctx->symbol_table.symtab)) +
                           ctx->symbol_table.first_thunk_symbol + 2 * t;
        uint16_t shndx =
            ld::symbol_section_index_of_input_section(ctx, th->thunk_section);
        ld::symbol_record_store(d, ctx->symbol_table.strtab, &so, th->name,
                                ld::StbLocal << 4 | ld::SttFunc, 0, shndx,
                                ld::a64_ld_thunk_address(ctx, t), th->size);
        ld::symbol_record_store(d + 1, ctx->symbol_table.strtab, &so, "$x",
                                ld::StbLocal << 4 | ld::SttNotype, 0, shndx,
                                ld::a64_ld_thunk_address(ctx, t), 0);
    }
    ld::parallel_for(ctx->inputs.objects.size(), ld::local_symbols_write, ctx);
    ld::parallel_for((ctx->symbol_table.global_count + 4095) / 4096,
                     ld::global_symbols_write, ctx);
}

} // namespace ld

} // extern "C++"
