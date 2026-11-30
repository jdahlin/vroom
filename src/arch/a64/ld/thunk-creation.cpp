/* arm64 thunk pass: calls out of branch range get thunks, as lld does (a part of the ELF linker, ld/ld-internal.h) */

#include "common/literal.h"
#include "../../../ld/ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- thunk pass ---------------- */

/* call relocations of an ld_input_section_description in thunk-pass order, with the destination
 * resolved to (plain input section, offset) where the layout cannot change
 * which section it is; anything else (script symbols, merge sections,
 * undefined, absolute, discarded) takes ld_relocation_target_find() every pass */
struct a64_ld_call {
    uint32_t input_section, relocation_index, destination_section, thunk;
    uint64_t destination_offset;
};
static void a64_ld_thunk_calls_collect(ld::Context *ctx,
                                       ld::InputSectionDescription *d)
{
    uint32_t n = 0;
    for (auto section : d->sections) {
        ld::InputSection *is = &ctx->inputs.sections.v[section];
        if (is->object == LD_NONE)
            continue;
        for (auto &rela : is->rela_range()) {
            uint32_t type = static_cast<uint32_t>(rela.r_info);
            n += type == ld::R_AARCH64_CALL26 || type == ld::R_AARCH64_JUMP26;
        }
    }
    d->calls = static_cast<a64_ld_call *>(
        ld::region_alloc(static_cast<size_t>(n) * sizeof(a64_ld_call) + 1));
    d->call_count = 0;
    for (auto section : d->sections) {
        uint32_t si = section;
        ld::InputSection *is = &ctx->inputs.sections.v[si];
        if (is->object == LD_NONE)
            continue;
        ld::Object *o = ctx->inputs.objects.v[is->object];
        for (uint32_t r = 0; r < is->rela_count; r++) {
            const ld::elf_rela *rl = &is->rela[r];
            uint32_t type = static_cast<uint32_t>(rl->r_info);
            if (type != ld::R_AARCH64_CALL26 && type != ld::R_AARCH64_JUMP26)
                continue;
            a64_ld_call *c = &d->calls[d->call_count++];
            c->input_section = si;
            c->relocation_index = r;
            c->destination_section = LD_NONE;
            c->thunk =
                LD_NONE; /* a64_ld_thunk_relocation_find(si, r), kept in step with a64_ld_thunk_relocation_record */
            uint32_t symi = rl->r_info >> 32;
            uint32_t sec = LD_NONE;
            uint64_t val = 0;
            if (symi >= o->first_global_index) {
                ld::GlobalSymbol *g =
                    &ctx->symbols.globals
                         [o->global_slots[symi - o->first_global_index]];
                if (g->state == ld::LD_SYMBOL_STATE_OBJECT && !g->demoted &&
                    g->input_section != LD_NONE) {
                    sec = g->input_section;
                    val = g->value;
                }
            } else {
                const ld::elf_symbol *y = &o->symbols[symi];
                if (y->st_shndx != ld::SHN_UNDEF && y->st_shndx < 0xff00) {
                    sec = o->first_input_section + y->st_shndx;
                    if ((y->st_info & 15) == ld::STT_SECTION) {
                        val = 0;
                    } else {
                        val = y->st_value;
                    }
                }
            }
            if (sec == LD_NONE)
                continue;
            ld::InputSection *ds = &ctx->inputs.sections.v[sec];
            if (ds->kind != ld::LD_SECTION_KIND_NORMAL ||
                ds->output_section == LD_NONE ||
                ds->output_section == LD_OUTPUT_SECTION_DISCARD)
                continue;
            c->destination_section = sec;
            c->destination_offset = val + static_cast<uint64_t>(rl->r_addend);
        }
    }
}

VPRIV bool a64_ld_thunks_create(ld::Context *ctx, int pass)
{
    bool changed = false;
    ld::RelocationTarget t;
    for (uint32_t c = 0; c < ctx->script.commands.n; c++) {
        if (ctx->script.commands.v[c].kind != ld::LD_COMMAND_OUTPUT_SECTION)
            continue;
        uint32_t oi = ctx->script.commands.v[c].index;
        ld::OutputSection *os = &ctx->script.sections.v[oi];
        if (!os->live || (os->flags & (ld::SHF_ALLOC | ld::SHF_EXECINSTR)) !=
                             (ld::SHF_ALLOC | ld::SHF_EXECINSTR))
            continue;
        for (const auto &command : os->commands) {
            if (command.kind != ld::LD_COMMAND_INPUT_SECTION_DESCRIPTION)
                continue;
            uint32_t di = command.index;
            ld::InputSectionDescription *d =
                &ctx->script.input_descriptions.v[di];
            if (pass == 0 && d->sections.n) {
                ld::InputSection *last =
                    &ctx->inputs.sections.v[d->sections.v[d->sections.n - 1]];
                d->thunk_offset = last->offset + last->size;
            }
            if (pass == 0)
                a64_ld_thunk_calls_collect(ctx, d);
            uint32_t cur = LD_NONE;
            uint64_t base = 0;
            for (uint32_t ci = 0; ci < d->call_count; ci++) {
                a64_ld_call *c2 = &d->calls[ci];
                uint32_t si = c2->input_section, r = c2->relocation_index;
                ld::InputSection *is = &ctx->inputs.sections.v[si];
                ld::Object *o = ctx->inputs.objects.v[is->object];
                if (si != cur) {
                    cur = si;
                    base = ld::input_section_address(ctx, si, 0);
                }
                const ld::elf_rela *rl = &is->rela[r];
                uint64_t src = base + rl->r_offset;
                {
                    uint32_t th = c2->thunk;
                    if (th != LD_NONE) {
                        if (ld::a64_ld_branch_is_in_range(
                                src, ld::a64_ld_thunk_address(ctx, th)))
                            continue;
                    }
                    if (c2->destination_section != LD_NONE) {
                        /* same value as ld_relocation_target_find(): a plain input section */
                        const ld::InputSection *ds =
                            &ctx->inputs.sections.v[c2->destination_section];
                        t.address =
                            ctx->script.sections.v[ds->output_section].address +
                            ds->offset + c2->destination_offset;
                    } else {
                        ld::relocation_target_find(ctx, o, rl->r_info >> 32,
                                                   rl->r_addend, &t);
                        if (t.is_undefined)
                            continue;
                    }
                    if (ld::a64_ld_branch_is_in_range(src, t.address))
                        continue;
                    /* find a compatible thunk in range */
                    uint32_t dg = LD_NONE, dsec = LD_NONE;
                    uint64_t dval = 0;
                    uint32_t symi = rl->r_info >> 32;
                    if (symi >= o->first_global_index) {
                        dg = o->global_slots[symi - o->first_global_index];
                        ld::GlobalSymbol *gs = &ctx->symbols.globals[dg];
                        if (gs->state == ld::LD_SYMBOL_STATE_OBJECT &&
                            gs->input_section != LD_NONE) {
                            dsec = gs->input_section;
                            dval = gs->value;
                        }
                    } else {
                        const ld::elf_symbol *y = &o->symbols[symi];
                        dsec = o->first_input_section + y->st_shndx;
                        dval = y->st_value;
                    }
                    uint32_t found = LD_NONE;
                    for (uint32_t x = 0; x < ctx->relocations.thunks.n; x++) {
                        ld::a64_ld_thunk *tx = &ctx->relocations.thunks.v[x];
                        bool same;
                        if (dsec != LD_NONE) {
                            same = (tx->input_section == dsec &&
                                    tx->value == dval);
                        } else {
                            same = (tx->global_symbol == dg &&
                                    tx->input_section == LD_NONE);
                        }
                        if (same && tx->addend == rl->r_addend &&
                            ld::a64_ld_branch_is_in_range(
                                src, ld::a64_ld_thunk_address(ctx, x))) {
                            found = x;
                            break;
                        }
                    }
                    if (found == LD_NONE) {
                        if (d->thunk_section == LD_NONE) {
                            uint32_t ts = ld::input_section_create(
                                ctx, ".text.thunk", ld::LD_SECTION_KIND_THUNK,
                                ld::SHT_PROGBITS,
                                ld::SHF_ALLOC | ld::SHF_EXECINSTR, 4);
                            d = &ctx->script.input_descriptions.v[di];
                            VVEC_PUSH(
                                ctx->relocations.thunk_sections,
                                (VCC_LITERAL(ld::a64_ld_thunk_section, 0)),
                                ld::region_alloc);
                            ctx->inputs.sections.v[ts].auxiliary_index =
                                ctx->relocations.thunk_sections.n - 1;
                            ctx->inputs.sections.v[ts].output_section = oi;
                            ctx->inputs.sections.v[ts].input_description = di;
                            ctx->inputs.sections.v[ts].offset = d->thunk_offset;
                            d->thunk_section = ts;
                        }
                        unsigned int selected;
                        if (dsec == LD_NONE) {
                            selected = dg;
                        } else {
                            selected = LD_NONE;
                        }
                        ld::a64_ld_thunk tn = {.global_symbol = selected,
                                               .input_section = dsec,
                                               .value = dval,
                                               .addend = rl->r_addend,
                                               .thunk_section =
                                                   d->thunk_section};
                        if (dg != LD_NONE) {
                            if (dsec == LD_NONE) {
                                tn.global_symbol = dg;
                            } else {
                                tn.global_symbol = LD_NONE;
                            }
                        }
                        const char *dn;
                        if (dg != LD_NONE) {
                            dn = ld::global_name(ctx, dg);
                        } else {
                            dn = o->string_table + o->symbols[symi].st_name;
                        }
                        char *nm = static_cast<char *>(
                            ld::region_alloc(strlen(dn) + 20));
                        sprintf(nm, "__AArch64ADRPThunk_%s", dn);
                        tn.name = nm;
                        ld::a64_ld_thunk_section *tsx =
                            &ctx->relocations.thunk_sections
                                 .v[ctx->inputs.sections.v[d->thunk_section]
                                        .auxiliary_index];
                        tn.offset = 0;
                        VVEC_PUSH(ctx->relocations.thunks, tn,
                                  ld::region_alloc);
                        VVEC_PUSH(tsx->list, ctx->relocations.thunks.n - 1,
                                  ld::region_alloc);
                        found = ctx->relocations.thunks.n - 1;
                        changed = true;
                    }
                    ld::a64_ld_thunk_relocation_record(ctx, si, r, found);
                    c2->thunk = found;
                }
            }
            /* assign thunk offsets in this ld_input_section_description's thunk section */
            if (d->thunk_section != LD_NONE) {
                ld::InputSection *ts =
                    &ctx->inputs.sections.v[d->thunk_section];
                ld::a64_ld_thunk_section *tsx =
                    &ctx->relocations.thunk_sections.v[ts->auxiliary_index];
                uint64_t off = 0;
                for (auto entry : tsx->list) {
                    ld::a64_ld_thunk *tx = &ctx->relocations.thunks.v[entry];
                    tx->offset = static_cast<uint32_t>(off);
                    /* getMayUseShortThunk(): b if the destination is within
					   +-128 MiB, decided against the current layout */
                    if (!tx->is_long) {
                        int64_t dd = static_cast<int64_t>(
                            ld::a64_ld_thunk_destination(ctx, entry) -
                            ld::a64_ld_thunk_address(ctx, entry));
                        tx->is_long = !ld::value_fits_signed(dd, 28);
                    }
                    if (tx->is_long) {
                        tx->size = 12;
                    } else {
                        tx->size = 4;
                    }
                    off += tx->size;
                }
                if (off != ts->size)
                    changed = true;
                ts->size = off;
            }
        }
    }
    /* merge newly created thunk sections into their ld_input_section_description lists */
    for (auto &input_description : ctx->script.input_descriptions) {
        ld::InputSectionDescription *d = &input_description;
        if (d->thunk_section == LD_NONE)
            continue;
        bool present = false;
        for (uint32_t s = d->sections.n; s-- > 0;)
            if (d->sections.v[s] == d->thunk_section) {
                present = true;
                break;
            }
        if (present)
            continue;
        /* before trailing sections that start at or after the thunk offset */
        uint32_t pos = d->sections.n;
        while (pos > 0 &&
               ctx->inputs.sections.v[d->sections.v[pos - 1]].offset >=
                   d->thunk_offset)
            pos--;
        VVEC_PUSH(d->sections, 0, ld::region_alloc);
        memmove(&d->sections.v[pos + 1], &d->sections.v[pos],
                (d->sections.n - 1 - pos) * sizeof(uint32_t));
        d->sections.v[pos] = d->thunk_section;
    }
    return changed;
}

} // namespace ld
