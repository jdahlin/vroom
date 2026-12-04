/* ld -r: relocatable output. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ================= ld -r ================= */

/*
 * Relocatable output (vmlinux.o for modpost).  Input sections are grouped
 * by name into output sections in order of first appearance, contents are
 * copied unrelocated and every relocation is re-emitted: section-symbol
 * references move to the output section's symbol with the input section's
 * offset folded into the addend.  SHF_MERGE sections are concatenated, not
 * deduplicated, and .llvm_addrsig is dropped (its symbol indices would be
 * stale).  Byte identity with lld is not a goal here; modpost's view is.
 */

static uint32_t relocatable_section_find(ld::Context *ctx, const char *name)
{
    uint32_t h = ld::name_hash(name, strlen(name));
    uint32_t j = h & ctx->relocatable.section_map_mask;
    while (ctx->relocatable.section_map[j] != LD_NONE) {
        ld::RelocatableSection *r =
            &ctx->relocatable.sections.v[ctx->relocatable.section_map[j]];
        if (r->hash == h && !strcmp(r->name, name))
            return ctx->relocatable.section_map[j];
        j = (j + 1) & ctx->relocatable.section_map_mask;
    }
    ld::RelocatableSection r = {.name = name, .hash = h, .alignment = 1};
    VVEC_PUSH(ctx->relocatable.sections, r, ld::region_alloc);
    ctx->relocatable.section_map[j] = ctx->relocatable.sections.n - 1;
    return ctx->relocatable.sections.n - 1;
}

/* an output section of its own (groups and their members, as lld -r) */
static uint32_t relocatable_section_create(ld::Context *ctx, const char *name)
{
    ld::RelocatableSection r = {.name = name,
                                .hash = ld::name_hash(name, strlen(name)),
                                .alignment = 1};
    VVEC_PUSH(ctx->relocatable.sections, r, ld::region_alloc);
    return ctx->relocatable.sections.n - 1;
}

static void relocatable_locals_count(void *arg, size_t i)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects.v[i];
    uint32_t n = 0;
    uint64_t str = 0;
    if (o->file_bytes)
        for (uint32_t s = 1; s < o->first_global_index && s < o->symbol_count;
             s++) {
            const ld::elf_symbol *y = &o->symbols[s];
            if ((y->st_info & 15) == ld::STT_SECTION)
                continue;
            n++;
            str += strlen(o->string_table + y->st_name) + 1;
        }
    o->kept_local_count = n;
    o->local_string_bytes = str;
    ctx->relocatable.local_symbol_map[i] = static_cast<uint32_t *>(
        o->first_global_index
            ? ld::region_alloc(o->first_global_index * sizeof(uint32_t))
            : nullptr);
}

static void relocatable_locals_write(void *arg, size_t i)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects.v[i];
    if (!o->file_bytes)
        return;
    ld::elf_symbol *d =
        reinterpret_cast<ld::elf_symbol *>(ctx->relocatable.image +
                                           ctx->relocatable.symtab_offset) +
        ctx->relocatable.local_first_index[i];
    uint32_t idx = static_cast<uint32_t>(ctx->relocatable.local_first_index[i]);
    uint64_t so = ctx->relocatable.local_string_offsets[i];
    uint8_t *strbuf = ctx->relocatable.image + ctx->relocatable.strtab_offset;
    for (uint32_t s = 1; s < o->first_global_index && s < o->symbol_count;
         s++) {
        const ld::elf_symbol *y = &o->symbols[s];
        if ((y->st_info & 15) == ld::STT_SECTION) {
            uint32_t sec = o->first_input_section + y->st_shndx;
            if (y->st_shndx < o->section_header_count &&
                ctx->inputs.sections.v[sec].kind != ld::LD_SECTION_KIND_NONE) {
                ctx->relocatable.local_symbol_map[i][s] =
                    ctx->relocatable.sections
                        .v[ctx->inputs.sections.v[sec].output_section]
                        .section_symbol;
            } else {
                ctx->relocatable.local_symbol_map[i][s] = 0;
            }
            continue;
        }
        uint16_t shndx = y->st_shndx;
        uint64_t val = y->st_value;
        if (shndx != ld::SHN_UNDEF && shndx < 0xff00) {
            ld::InputSection *is =
                &ctx->inputs.sections.v[o->first_input_section + shndx];
            if (is->kind == ld::LD_SECTION_KIND_NONE) {
                shndx = ld::SHN_UNDEF;
                val = 0;
            } else {
                shndx = static_cast<uint16_t>(
                    ctx->relocatable.sections.v[is->output_section]
                        .section_header_index);
                val += is->offset;
            }
        }
        ctx->relocatable.local_symbol_map[i][s] = idx++;
        ld::symbol_record_store(d++, strbuf, &so, o->string_table + y->st_name,
                                y->st_info, y->st_other, shndx, val,
                                y->st_size);
    }
}

static void relocatable_globals_write(void *arg, size_t c)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    uint32_t b = static_cast<uint32_t>(c * 4096),
             e = b + 4096 < ctx->symbols.order.n ? b + 4096
                                                 : ctx->symbols.order.n;
    uint8_t *strbuf = ctx->relocatable.image + ctx->relocatable.strtab_offset;
    for (uint32_t i = b; i < e; i++) {
        uint32_t g = ctx->symbols.order.v[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        ld::elf_symbol *d =
            reinterpret_cast<ld::elf_symbol *>(ctx->relocatable.image +
                                               ctx->relocatable.symtab_offset) +
            s->output_index;
        uint64_t so = s->value; /* string offset parked here, see below */
        uint16_t shndx = ld::SHN_UNDEF;
        uint64_t val = 0, size = 0;
        if (s->state == ld::LD_SYMBOL_STATE_OBJECT) {
            size = s->size;
            if (s->input_section == LD_NONE) {
                shndx = ld::SHN_ABS;
                val = ctx->inputs.objects.v[s->object]
                          ->symbols[s->symbol_index]
                          .st_value;
            } else if (ctx->inputs.sections.v[s->input_section].kind ==
                       ld::LD_SECTION_KIND_NONE) {
                size = 0; /* in a dropped group member: undefined (lld) */
            } else {
                ld::InputSection *is =
                    &ctx->inputs.sections.v[s->input_section];
                shndx = static_cast<uint16_t>(
                    ctx->relocatable.sections.v[is->output_section]
                        .section_header_index);
                val = is->offset + ctx->inputs.objects.v[s->object]
                                       ->symbols[s->symbol_index]
                                       .st_value;
            }
        }
        ld::symbol_record_store(d, strbuf, &so, ld::global_name(ctx, g),
                                static_cast<uint8_t>(s->binding << 4 | s->type),
                                s->visibility, shndx, val, size);
    }
}

static void relocatable_input_section_write(void *arg, size_t j)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    uint32_t si = ctx->output.write_jobs.v[j];
    ld::InputSection *is = &ctx->inputs.sections.v[si];
    ld::RelocatableSection *r =
        &ctx->relocatable.sections.v[is->output_section];
    if (is->type != ld::SHT_NOBITS && r->type != ld::SHT_NOBITS && is->size)
        memcpy(ctx->relocatable.image + r->offset + is->offset, is->data,
               is->size);
    if (!is->rela_count)
        return;
    ld::Object *o = ctx->inputs.objects.v[is->object];
    ld::elf_rela *d = reinterpret_cast<ld::elf_rela *>(ctx->relocatable.image +
                                                       r->rela_offset) +
                      is->first_dynamic_relocation;
    for (uint32_t k = 0; k < is->rela_count; k++) {
        const ld::elf_rela *rl = &is->rela[k];
        uint32_t symi = rl->r_info >> 32,
                 type = static_cast<uint32_t>(rl->r_info);
        int64_t addend = rl->r_addend;
        uint32_t ns;
        if (symi == 0) {
            ns = 0;
        } else if (symi >= o->first_global_index) {
            ns = ctx->symbols
                     .globals[o->global_slots[symi - o->first_global_index]]
                     .output_index;
        } else {
            const ld::elf_symbol *y = &o->symbols[symi];
            ns = ctx->relocatable.local_symbol_map[is->object][symi];
            if ((y->st_info & 15) == ld::STT_SECTION &&
                y->st_shndx < o->section_header_count) {
                ld::InputSection *t =
                    &ctx->inputs.sections
                         .v[o->first_input_section + y->st_shndx];
                if (t->kind == ld::LD_SECTION_KIND_NONE)
                    ld::error_report(
                        ctx, "%s:(%s): relocation against discarded section %s",
                        o->path, is->name, t->name);
                else
                    addend += t->offset;
            }
        }
        d[k].r_offset = rl->r_offset + is->offset;
        d[k].r_info = static_cast<uint64_t>(ns) << 32 | type;
        d[k].r_addend = addend;
    }
}

VPRIV int relocatable_link(ld::Context *ctx)
{
    /* global order and final binding */
    ld::global_order_build(ctx);
    ld::parallel_for(ctx->symbols.order.n, ld::global_symbol_finish_task, ctx);

    /* output sections by name, first appearance */
    uint32_t cap = 1024;
    while (cap < ctx->inputs.sections.n)
        cap *= 2;
    ctx->relocatable.section_map =
        static_cast<uint32_t *>(ld::region_alloc(cap * sizeof(uint32_t)));
    memset(ctx->relocatable.section_map, 0xff, cap * sizeof(uint32_t));
    ctx->relocatable.section_map_mask = cap - 1;
    for (uint32_t i = 0; i < ctx->inputs.sections.n; i++) {
        ld::InputSection *is = &ctx->inputs.sections.v[i];
        const ld::Object *io;
        if (is->object != LD_NONE) {
            io = ctx->inputs.objects.v[is->object];
        } else {
            io = nullptr;
        }
        const ld::elf_section_header *ih;
        if (io && is->section_header_index < io->section_header_count) {
            ih = &io->section_headers[is->section_header_index];
        } else {
            ih = nullptr;
        }

        if (ih && ih->sh_type == ld::SHT_GROUP) {
            /* a group whose members are kept (a later COMDAT copy is dropped) */
            const uint32_t *w = reinterpret_cast<const uint32_t *>(
                io->file_bytes + ih->sh_offset);
            uint32_t nw = static_cast<uint32_t>(ih->sh_size / 4);

            if (nw < 2 ||
                ctx->inputs.sections.v[io->first_input_section + w[1]].dropped)
                continue;
            uint32_t gi = ld::relocatable_section_create(ctx, ".group");
            ld::RelocatableSection *g = &ctx->relocatable.sections.v[gi];

            g->type = ld::SHT_GROUP;
            g->alignment = 4;
            g->entry_size = 4;
            g->group = i + 1;
            g->size = 4 * static_cast<uint64_t>(nw);
            is->output_section = gi;
            continue;
        }
        if (is->kind != ld::LD_SECTION_KIND_NORMAL)
            continue;
        bool member = ih && (ih->sh_flags & ld::SHF_GROUP);
        uint32_t ri;
        if (member) {
            ri = ld::relocatable_section_create(ctx, is->name);
        } else {
            ri = ld::relocatable_section_find(ctx, is->name);
        }
        ld::RelocatableSection *r = &ctx->relocatable.sections.v[ri];

        if (member) {
            r->is_group_member = true;
            is->flags |= ld::SHF_GROUP;
        }
        if (!r->sections.n) {
            r->type = is->type;
            r->flags = is->flags;
            r->entry_size = is->entry_size;
        } else {
            if (r->type != is->type &&
                !(r->type == ld::SHT_NOBITS && is->type == ld::SHT_NOBITS))
                r->type = ld::SHT_PROGBITS;
            if (r->entry_size != is->entry_size)
                r->entry_size = 0;
            r->flags |= is->flags;
        }
        if (is->alignment > r->alignment)
            r->alignment = is->alignment;
        is->output_section = ri;
        r->size = ld::value_align_up(r->size, is->alignment);
        is->offset = r->size;
        r->size += is->size;
        is->first_dynamic_relocation = static_cast<uint32_t>(r->rela_count);
        r->rela_count += is->rela_count;
        VVEC_PUSH(r->sections, i, ld::region_alloc);
    }
    ld::phase_time_report(ctx, "-r: output sections");

    /* section header indices and names */
    uint32_t sh = 1;
    uint64_t shs = 1;
    for (auto &section : ctx->relocatable.sections) {
        ld::RelocatableSection *r = &section;
        r->section_header_index = sh++;
        r->name_offset = static_cast<uint32_t>(shs);
        shs += strlen(r->name) + 1;
        if (r->rela_count) {
            r->rela_section_header_index = sh++;
            r->rela_name_offset = static_cast<uint32_t>(shs);
            shs += strlen(r->name) + 6;
        }
    }
    if (sh >= ld::SHN_LORESERVE) { /* e_shnum, st_shndx: 16 bits below it */
        ld::error_report(ctx, "-r: too many output sections (%u)", sh);
        return 1;
    }
    ctx->relocatable.symtab_index = sh++;
    ctx->relocatable.strtab_index = sh++;
    ctx->relocatable.shstrtab_index = sh++;
    ctx->relocatable.section_header_count = sh;
    uint64_t shs_symtab = shs;
    shs += 8;
    uint64_t shs_strtab = shs;
    shs += 8;
    uint64_t shs_shstrtab = shs;
    shs += 10;
    ctx->relocatable.shstrtab_size = shs;

    /* symbols: null, section symbols, locals per file, globals */
    ctx->relocatable.local_symbol_map = static_cast<uint32_t **>(
        ld::region_alloc(ctx->inputs.objects.n * sizeof(uint32_t *)));
    ld::parallel_for(ctx->inputs.objects.n, ld::relocatable_locals_count, ctx);
    ctx->relocatable.local_first_index = static_cast<uint64_t *>(
        ld::region_alloc(ctx->inputs.objects.n * sizeof(uint64_t)));
    ctx->relocatable.local_string_offsets = static_cast<uint64_t *>(
        ld::region_alloc(ctx->inputs.objects.n * sizeof(uint64_t)));
    uint64_t idx = 1 + ctx->relocatable.sections.n, str = 1;
    for (uint32_t i = 0; i < ctx->relocatable.sections.n; i++)
        ctx->relocatable.sections.v[i].section_symbol = 1 + i;
    for (uint32_t i = 0; i < ctx->inputs.objects.n; i++) {
        ctx->relocatable.local_first_index[i] = idx;
        ctx->relocatable.local_string_offsets[i] = str;
        idx += ctx->inputs.objects.v[i]->kept_local_count;
        str += ctx->inputs.objects.v[i]->local_string_bytes;
    }
    ctx->relocatable.local_count = idx;
    for (uint32_t i = 0; i < ctx->symbols.order.n; i++) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order.v[i]];
        s->output_index = static_cast<uint32_t>(idx++);
        /* s->value is unused for -r output: park the string offset there */
        s->value = str;
        str += strlen(ld::global_name(ctx, ctx->symbols.order.v[i])) + 1;
    }
    ctx->relocatable.symbol_count = idx;
    uint64_t strsz = str;

    /* file layout */
    uint64_t off = sizeof(ld::elf_file_header);
    for (auto &section : ctx->relocatable.sections) {
        ld::RelocatableSection *r = &section;
        off = ld::value_align_up(off, r->alignment);
        r->offset = off;
        if (r->type != ld::SHT_NOBITS)
            off += r->size;
    }
    off = ld::value_align_up(off, 8);
    for (auto &section : ctx->relocatable.sections) {
        ld::RelocatableSection *r = &section;
        if (!r->rela_count)
            continue;
        r->rela_offset = off;
        off += r->rela_count * sizeof(ld::elf_rela);
    }
    ctx->relocatable.symtab_offset = off;
    off += ctx->relocatable.symbol_count * sizeof(ld::elf_symbol);
    ctx->relocatable.strtab_offset = off;
    off += strsz;
    ctx->relocatable.shstrtab_offset = off;
    off += ctx->relocatable.shstrtab_size;
    uint64_t shoff_r = ld::value_align_up(off, 8);
    uint64_t fsize =
        shoff_r + static_cast<uint64_t>(ctx->relocatable.section_header_count) *
                      sizeof(ld::elf_section_header);
    ctx->relocatable.image =
        static_cast<uint8_t *>(ld::region_large_alloc(fsize));
    ld::phase_time_report(ctx, "-r: layout");

    /* contents and relocations */
    ctx->output.write_jobs.n = 0;
    for (uint32_t i = 0; i < ctx->relocatable.sections.n; i++)
        for (uint32_t k = 0; k < ctx->relocatable.sections.v[i].sections.n; k++)
            VVEC_PUSH(ctx->output.write_jobs,
                      ctx->relocatable.sections.v[i].sections.v[k],
                      ld::region_alloc);
    /* local maps must exist before relocations are rewritten */
    ld::parallel_for(ctx->inputs.objects.n, ld::relocatable_locals_write, ctx);
    ld::parallel_for(ctx->output.write_jobs.n,
                     ld::relocatable_input_section_write, ctx);
    ld::parallel_for((ctx->symbols.order.n + 4095) / 4096,
                     ld::relocatable_globals_write, ctx);
    /* groups: the flag word, then the members' output indices (a .rela member: its section's) */
    for (auto &section : ctx->relocatable.sections) {
        ld::RelocatableSection *g = &section;

        if (!g->group)
            continue;
        const ld::InputSection *gs = &ctx->inputs.sections.v[g->group - 1];
        const ld::Object *o = ctx->inputs.objects.v[gs->object];
        const ld::elf_section_header *h =
            &o->section_headers[gs->section_header_index];
        const uint32_t *w =
            reinterpret_cast<const uint32_t *>(o->file_bytes + h->sh_offset);
        uint32_t *d = static_cast<uint32_t *>(
                     static_cast<void *>(ctx->relocatable.image + g->offset)),
                 n = 0;

        d[n++] = w[0];
        for (uint64_t k = 1; k < h->sh_size / 4; k++) {
            const ld::elf_section_header *m = &o->section_headers[w[k]];
            const ld::InputSection *mi =
                &ctx->inputs.sections
                     .v[o->first_input_section +
                        (m->sh_type == ld::SHT_RELA ? m->sh_info : w[k])];

            if (mi->kind == ld::LD_SECTION_KIND_NONE ||
                mi->output_section == LD_NONE)
                continue;
            uint32_t x;
            if (m->sh_type == ld::SHT_RELA) {
                x = ctx->relocatable.sections.v[mi->output_section]
                        .rela_section_header_index;
            } else {
                x = ctx->relocatable.sections.v[mi->output_section]
                        .section_header_index;
            }

            if (x)
                d[n++] = x;
        }
        g->size = 4 * static_cast<uint64_t>(n);
    }
    {
        ld::elf_symbol *sy = reinterpret_cast<ld::elf_symbol *>(
            ctx->relocatable.image + ctx->relocatable.symtab_offset);
        for (uint32_t i = 0; i < ctx->relocatable.sections.n; i++)
            sy[1 + i] = VCC_LITERAL(
                ld::elf_symbol, .st_info = ld::STB_LOCAL << 4 | ld::STT_SECTION,
                .st_shndx = (uint16_t)(ctx->relocatable.sections.v[i]
                                           .section_header_index));
    }
    ld::phase_time_report(ctx, "-r: copy, relocations, symbols");

    /* headers */
    char *shstr = reinterpret_cast<char *>(ctx->relocatable.image) +
                  ctx->relocatable.shstrtab_offset;
    ld::elf_section_header *shd = reinterpret_cast<ld::elf_section_header *>(
        ctx->relocatable.image + shoff_r);
    for (auto &section : ctx->relocatable.sections) {
        ld::RelocatableSection *r = &section;
        strcpy(shstr + r->name_offset, r->name);
        shd[r->section_header_index] = VCC_LITERAL(
            ld::elf_section_header, .sh_name = r->name_offset,
            .sh_type = r->type, .sh_flags = r->flags, .sh_offset = r->offset,
            .sh_size = r->size, .sh_addralign = r->alignment,
            .sh_entsize = r->entry_size);
        if (r->group) { /* sh_link the symbol table, sh_info the signature */
            const ld::InputSection *gs = &ctx->inputs.sections.v[r->group - 1];
            const ld::Object *o = ctx->inputs.objects.v[gs->object];
            uint32_t y = o->section_headers[gs->section_header_index].sh_info;

            shd[r->section_header_index].sh_size = r->size;
            shd[r->section_header_index].sh_link =
                ctx->relocatable.symtab_index;
            if (y >= o->first_global_index) {
                shd[r->section_header_index].sh_info =
                    ctx->symbols
                        .globals[o->global_slots[y - o->first_global_index]]
                        .output_index;
            } else {
                shd[r->section_header_index].sh_info =
                    ctx->relocatable.local_symbol_map[gs->object][y];
            }
        }
        if (r->rela_count) {
            sprintf(shstr + r->rela_name_offset, ".rela%s", r->name);
            shd[r->rela_section_header_index] = VCC_LITERAL(
                ld::elf_section_header, .sh_name = r->rela_name_offset,
                .sh_type = ld::SHT_RELA,
                .sh_flags = ld::SHF_INFO_LINK |
                            (r->is_group_member ? ld::SHF_GROUP : 0),
                .sh_offset = r->rela_offset,
                .sh_size = r->rela_count * sizeof(ld::elf_rela),
                .sh_link = ctx->relocatable.symtab_index,
                .sh_info = r->section_header_index, .sh_addralign = 8,
                .sh_entsize = sizeof(ld::elf_rela));
        }
    }
    strcpy(shstr + shs_symtab, ".symtab");
    strcpy(shstr + shs_strtab, ".strtab");
    strcpy(shstr + shs_shstrtab, ".shstrtab");
    shd[ctx->relocatable.symtab_index] = VCC_LITERAL(
        ld::elf_section_header, .sh_name = (uint32_t)(shs_symtab),
        .sh_type = ld::SHT_SYMTAB, .sh_offset = ctx->relocatable.symtab_offset,
        .sh_size = ctx->relocatable.symbol_count * sizeof(ld::elf_symbol),
        .sh_link = ctx->relocatable.strtab_index,
        .sh_info = (uint32_t)(ctx->relocatable.local_count), .sh_addralign = 8,
        .sh_entsize = sizeof(ld::elf_symbol));
    shd[ctx->relocatable.strtab_index] = VCC_LITERAL(
        ld::elf_section_header, .sh_name = (uint32_t)(shs_strtab),
        .sh_type = ld::SHT_STRTAB, .sh_offset = ctx->relocatable.strtab_offset,
        .sh_size = strsz, .sh_addralign = 1);
    shd[ctx->relocatable.shstrtab_index] = VCC_LITERAL(
        ld::elf_section_header, .sh_name = (uint32_t)(shs_shstrtab),
        .sh_type = ld::SHT_STRTAB,
        .sh_offset = ctx->relocatable.shstrtab_offset,
        .sh_size = ctx->relocatable.shstrtab_size, .sh_addralign = 1);
    ld::elf_file_header *eh =
        reinterpret_cast<ld::elf_file_header *>(ctx->relocatable.image);
    memcpy(eh->e_ident, "\177ELF\2\1\1", 7);
    eh->e_type = 1;
    if (ctx->inputs.x86) {
        eh->e_machine = 62;
    } else {
        eh->e_machine = 183;
    }
    eh->e_version = 1;
    eh->e_shoff = shoff_r;
    eh->e_ehsize = sizeof(ld::elf_file_header);
    eh->e_shentsize = sizeof(ld::elf_section_header);
    eh->e_shnum = static_cast<uint16_t>(ctx->relocatable.section_header_count);
    eh->e_shstrndx = static_cast<uint16_t>(ctx->relocatable.shstrtab_index);
    if (std::atomic_load(&ctx->diagnostics.error_count)) {
        munmap(ctx->relocatable.image, fsize);
        return 1;
    }
    ctx->output.image = ctx->relocatable.image;
    ctx->layout.file_size = fsize;
    int rc = ld::output_file_write(ctx);
    ld::phase_time_report(ctx, "-r: write");
    ld::region_unmap(ctx->relocatable.image, fsize);
    ctx->output.image = nullptr;
    for (auto object : ctx->inputs.objects)
        ld::object_unmap(object);
    ld::global_table_free(ctx);
    memset(&ctx->relocatable.sections, 0, sizeof ctx->relocatable.sections);
    if (rc || std::atomic_load(&ctx->diagnostics.error_count)) {
        return 1;
    } else {
        return 0;
    }
}

} // namespace ld
