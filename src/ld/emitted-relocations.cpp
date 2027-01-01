/* --emit-relocs: the inputs' relocations kept beside the linked output, for a tool that moves code afterwards
   (BOLT).  As lld's: a .rela.X of no segment for each output section X, its records with the types as read, their
   places as addresses.  A local symbol the output has none of is its section's plus an offset. */

module;

#include "common/literal.h"
#include <stdint.h>
#include <stddef.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

void emitted_relocations_collect(ld::Context *ctx)
{
    for (auto output_section : ctx->layout.output_sections) {
        const ld::OutputSection *os = &ctx->script.sections[output_section];
        uint64_t count = 0;
        uint32_t index = ctx->output.emitted.size();
        for (const auto &command : os->commands) {
            if (command.kind != ld::LdCommandInputSectionDescription)
                continue;
            for (auto section :
                 ctx->script.input_descriptions[command.index].sections) {
                const ld::InputSection *is = &ctx->inputs.sections[section];
                if (is->kind != ld::LdSectionKindNormal || !is->rela_count ||
                    is->object == LD_NONE)
                    continue;
                ctx->output.emitted_jobs.push_back(
                    ld::EmittedJob{.input_section = section,
                                   .emitted = index,
                                   .first = count});
                count += is->rela_count;
            }
        }
        if (count)
            ctx->output.emitted.push_back(ld::EmittedRelocations{
                .output_section = output_section, .count = count});
    }
}

uint64_t emitted_relocations_place(ld::Context *ctx, uint64_t offset)
{
    for (auto &emitted : ctx->output.emitted) {
        emitted.offset = common::valign_up(offset, 8);
        offset = emitted.offset + emitted.count * sizeof(ld::ElfRela);
    }
    return offset;
}

void emitted_relocations_headers_write(ld::Context *ctx,
                                       ld::ElfSectionHeader *d)
{
    uint32_t symtab = ld::symbol_section_index_of_input_section(
        ctx, ctx->output.symtab_section);
    for (const auto &emitted : ctx->output.emitted)
        *d++ = VCC_LITERAL(
            ld::ElfSectionHeader, .sh_name = emitted.name_offset,
            .sh_type = ld::ShtRela, .sh_flags = ld::ShfInfoLink,
            .sh_offset = emitted.offset,
            .sh_size = emitted.count * sizeof(ld::ElfRela), .sh_link = symtab,
            .sh_info = ctx->script.sections[emitted.output_section]
                           .section_header_index,
            .sh_addralign = 8, .sh_entsize = sizeof(ld::ElfRela));
}

void section_symbols_write(ld::Context *ctx)
{
    auto *symbols = static_cast<ld::ElfSymbol *>(
        static_cast<void *>(ctx->symbol_table.symtab));
    for (auto output_section : ctx->layout.output_sections) {
        const ld::OutputSection *os = &ctx->script.sections[output_section];
        symbols[os->section_header_index] = VCC_LITERAL(
            ld::ElfSymbol, .st_info = ld::StbLocal << 4 | ld::SttSection,
            .st_shndx = static_cast<uint16_t>(os->section_header_index),
            .st_value = os->address);
    }
}

/* the output's index of `o`'s local symbol `symbol`, 0: it was not kept */
static uint32_t kept_local_index(const ld::Object *o, uint32_t symbol)
{
    uint32_t low = 0, high = o->kept_local_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (o->kept_locals[middle][0] < symbol)
            low = middle + 1;
        else
            high = middle;
    }
    if (low == o->kept_local_count || o->kept_locals[low][0] != symbol)
        return 0;
    return o->first_local_output_index + low;
}

/* `r`, whose symbol and addend are `o`'s, against the output's symbols; one of
   what the output lacks is R_*_NONE */
static void output_symbol_set(ld::Context *ctx, const ld::Object *o,
                              ld::ElfRela *r)
{
    auto symbol = static_cast<uint32_t>(r->r_info >> 32);
    auto type = static_cast<uint32_t>(r->r_info);
    if (!symbol)
        return;
    const ld::ElfSymbol *y = &o->symbols[symbol];
    uint32_t index = 0;
    if (symbol >= o->first_global_index) {
        uint32_t g = o->global_slots[symbol - o->first_global_index];
        if (ld::global_symbol_is_in_symbol_table(ctx, g))
            index = ctx->symbols.globals[g].output_index;
    } else {
        index = kept_local_index(o, symbol);
        if (!index && y->st_shndx == ld::ShnAbs) {
            r->r_info = type;
            r->r_addend += static_cast<int64_t>(y->st_value);
            return;
        }
        if (!index && ld::symbol_is_in_section(y)) {
            uint32_t section =
                o->first_input_section + ld::symbol_section(o, y);
            uint32_t output = ld::input_section_output_section(ctx, section);
            if (ctx->inputs.sections[section].kind != ld::LdSectionKindNone &&
                output != LD_NONE && output != LD_OUTPUT_SECTION_DISCARD) {
                const ld::OutputSection *os = &ctx->script.sections[output];
                /* (of a section symbol the addend says which string) */
                auto addend = static_cast<uint64_t>(r->r_addend);
                uint64_t to = 0;
                if ((y->st_info & 15) == ld::SttSection)
                    to = ld::input_section_address(ctx, section,
                                                   y->st_value + addend);
                else
                    to = ld::input_section_address(ctx, section, y->st_value) +
                         addend;
                index = os->section_header_index;
                r->r_addend = static_cast<int64_t>(to - os->address);
            }
        }
    }
    r->r_info = static_cast<uint64_t>(index) << 32 | type;
    if (!index) {
        r->r_info = 0;
        r->r_addend = 0;
    }
}

void emitted_relocations_write(void *arg, size_t j)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    const ld::EmittedJob job = ctx->output.emitted_jobs[j];
    const ld::InputSection *is = &ctx->inputs.sections[job.input_section];
    const ld::Object *o = ctx->inputs.objects[is->object];
    auto *d =
        static_cast<ld::ElfRela *>(static_cast<void *>(
            ctx->output.image + ctx->output.emitted[job.emitted].offset)) +
        job.first;
    for (const auto &rela : is->rela_range()) {
        *d = rela;
        d->r_offset =
            ld::input_section_address(ctx, job.input_section, rela.r_offset);
        ld::output_symbol_set(ctx, o, d);
        d++;
    }
}

} // namespace ld
} // extern "C++"
