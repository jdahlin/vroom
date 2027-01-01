/* The section name table, the ELF and section headers, synthetic contents and the build id. */
module;

#include "common/bytes.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- output ---------------- */

void section_name_table_build(ld::Context *ctx)
{
    /* deduplicated, in section header order (StringTableBuilder in insertion order) */
    size_t cap = 1;
    for (auto output_section : ctx->layout.output_sections)
        cap += strlen(ctx->script.sections[output_section].name) + 1;
    for (const auto &emitted : ctx->output.emitted)
        cap += strlen(".rela") +
               strlen(ctx->script.sections[emitted.output_section].name) + 1;
    ctx->output.shstrtab = static_cast<uint8_t *>(ld::region_alloc(cap));
    size_t n = 1;
    for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
        ld::OutputSection *os =
            &ctx->script.sections[ctx->layout.output_sections[i]];
        size_t l = strlen(os->name);
        uint32_t found = LD_NONE;
        for (auto entry : common::vspan(ctx->layout.output_sections.data(), i))
            if (!strcmp(ctx->script.sections[entry].name, os->name)) {
                found = ctx->script.sections[entry].name_offset;
                break;
            }
        if (found != LD_NONE) {
            os->name_offset = found;
            continue;
        }
        memcpy(ctx->output.shstrtab + n, os->name, l + 1);
        os->name_offset = static_cast<uint32_t>(n);
        n += l + 1;
    }
    for (auto &emitted : ctx->output.emitted) {
        emitted.name_offset = static_cast<uint32_t>(n);
        const char *name = ctx->script.sections[emitted.output_section].name;
        size_t length = strlen(name) + 1;
        memcpy(ctx->output.shstrtab + n, ".rela", 5);
        memcpy(ctx->output.shstrtab + n + 5, name, length);
        n += 5 + length;
    }
    ctx->inputs.sections[ctx->output.shstrtab_section].size = n;
}

void headers_write(ld::Context *ctx)
{
    auto *eh = common::object_at<ld::ElfFileHeader>(ctx->output.image);
    memcpy(eh->e_ident.data(), "\177ELF\2\1\1", 7);
    if (ctx->options.relocatable) {
        eh->e_type = 1;
    } else if (ctx->options.shared || ctx->options.pie) {
        eh->e_type = 3;
    } else {
        eh->e_type = 2;
    }
    if (ctx->inputs.x86) {
        eh->e_machine = 62;
    } else {
        eh->e_machine = 183;
    }
    eh->e_version = 1;
    /* lld: -e, else ENTRY(), else _start (silently absent) */
    const char *en = nullptr;
    if (ctx->options.entry) {
        en = ctx->options.entry;
    } else if (ctx->script.entry) {
        en = ctx->script.entry;
    } else {
        en = "_start";
    }
    uint32_t eg = ld::global_name_find(ctx, en);
    if (!ctx->options.relocatable &&
        (ctx->options.entry || ctx->script.entry) &&
        (eg == LD_NONE ||
         ctx->symbols.globals[eg].state == ld::LdSymbolStateUndefined))
        ld::warning_report(
            ctx, "cannot find entry symbol %s; not setting start address", en);
    if (!ctx->options.relocatable) {
        if (eg != LD_NONE &&
            ctx->symbols.globals[eg].state != ld::LdSymbolStateUndefined) {
            eh->e_entry = ld::global_symbol_address(ctx, eg);
        } else {
            eh->e_entry = 0;
        }
    }
    if (!ctx->layout.program_headers.empty()) {
        eh->e_phoff = sizeof(ld::ElfFileHeader);
    } else {
        eh->e_phoff = 0;
    }
    eh->e_shoff = ctx->layout.section_header_offset;
    eh->e_ehsize = sizeof(ld::ElfFileHeader);
    if (!ctx->layout.program_headers.empty()) {
        eh->e_phentsize = static_cast<uint16_t>(sizeof(ld::ElfProgramHeader));
    } else {
        eh->e_phentsize = 0;
    }
    eh->e_phnum = static_cast<uint16_t>(ctx->layout.program_headers.size());
    eh->e_shentsize = sizeof(ld::ElfSectionHeader);
    eh->e_shnum = static_cast<uint16_t>(ctx->layout.output_sections.size() +
                                        ctx->output.emitted.size() + 1);
    eh->e_shstrndx =
        static_cast<uint16_t>(ctx->script
                                  .sections[ld::input_section_output_section(
                                      ctx, ctx->output.shstrtab_section)]
                                  .section_header_index);
    if (!ctx->layout.program_headers.empty())
        memcpy(ctx->output.image + sizeof(ld::ElfFileHeader),
               ctx->layout.program_headers.data(),
               ctx->layout.program_headers.size() *
                   sizeof(ld::ElfProgramHeader));
    auto *sh = common::object_at<ld::ElfSectionHeader>(
        ctx->output.image + ctx->layout.section_header_offset);
    for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
        ld::OutputSection *os =
            &ctx->script.sections[ctx->layout.output_sections[i]];
        ld::ElfSectionHeader *d = &sh[i + 1];
        d->sh_name = os->name_offset;
        d->sh_type = os->type;
        d->sh_flags = os->flags;
        d->sh_addr = os->address;
        d->sh_offset = os->offset;
        d->sh_size = os->size;
        d->sh_link = os->link;
        d->sh_info = os->info;
        d->sh_addralign = os->address_alignment;
        d->sh_entsize = os->entry_size;
    }
    ld::emitted_relocations_headers_write(
        ctx, sh + ctx->layout.output_sections.size() + 1);
}

void synthetic_sections_write(ld::Context *ctx)
{
    /* .rela.dyn, .symtab and .strtab were written in place */
    ld::InputSection *is = &ctx->inputs.sections[ctx->output.shstrtab_section];
    memcpy(ctx->output.image +
               ctx->script
                   .sections[ld::input_section_output_section(
                       ctx, ctx->output.shstrtab_section)]
                   .offset +
               is->offset,
           ctx->output.shstrtab, is->size);
}

/* --build-id: lld's "sha1"/"tree" ids are a BLAKE3 tree over 1 MiB chunks */
void build_id_write(ld::Context *ctx)
{
    if (ctx->output.build_id_section == LD_NONE)
        return;
    ld::InputSection *is = &ctx->inputs.sections[ctx->output.build_id_section];
    uint8_t *dst = ctx->output.image +
                   ctx->script
                       .sections[ld::input_section_output_section(
                           ctx, ctx->output.build_id_section)]
                       .offset +
                   is->offset + 16;
    size_t hl = is->size - 16;
    size_t nchunks = (ctx->layout.file_size + (1u << 20) - 1) >> 20;
    auto *hashes = static_cast<uint8_t *>(ld::region_alloc(nchunks * 20 + 32));
    if (!strcmp(ctx->options.build_id, "sha1") ||
        !strcmp(ctx->options.build_id, "tree")) {
        ld::BuildIdJob job = {.image = ctx->output.image,
                              .size = ctx->layout.file_size,
                              .hashes = hashes};
        ld::parallel_for(nchunks, ld::build_id_chunk_hash, &job);
        common::digest_blake3(hashes, nchunks * 20, dst, hl);
    } else if (!strcmp(ctx->options.build_id, "fast")) {
        /* xxh3 of the chunk hashes (lld: --build-id=fast is xxh3_64bits per chunk) */
        auto *h8 = static_cast<uint8_t *>(ld::region_alloc(nchunks * 8));
        for (size_t i = 0; i < nchunks; i++) {
            uint64_t b = static_cast<uint64_t>(i) << 20,
                     n = ctx->layout.file_size - b < (1u << 20)
                             ? ctx->layout.file_size - b
                             : (1u << 20);
            uint64_t x = common::digest_xxh3(ctx->output.image + b, n);
            memcpy(h8 + i * 8, &x, 8);
        }
        uint64_t x = common::digest_xxh3(h8, nchunks * 8);
        memcpy(dst, &x, 8);
    } else {
        ld::error_report(ctx, "--build-id=%s is not supported",
                         ctx->options.build_id);
    }
}

} // namespace ld

} // extern "C++"
