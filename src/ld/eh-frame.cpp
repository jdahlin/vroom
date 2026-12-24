/* Merging .eh_frame input into one output section as lld's EhFrameSection does: CIE/FDE splitting, deduplication and pieces. */

#include <array>
#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- .eh_frame (lld's EhFrameSection) ---------------- */

VPRIV bool eh_frame_is_input(ld::Context *ctx, const ld::InputSection *is)
{
    return is->kind == ld::LdSectionKindNormal && is->object != LD_NONE &&
           (is->flags & ld::ShfAlloc) && !strcmp(is->name, ".eh_frame") &&
           !ctx->options.relocatable;
}

/* the records of input section si, relocations given to the record holding them; NULL on error */
VPRIV ld::EhFrameRecord *eh_frame_records_split(ld::Context *ctx, uint32_t si,
                                                uint32_t *nrec)
{
    const ld::InputSection *is = &ctx->inputs.sections.v[si];
    const char *path = ctx->inputs.objects.v[is->object]->path;
    ld::EhFrameRecord *v = nullptr;
    uint32_t n = 0, cap = 0, r = 0;

    for (uint64_t off = 0; off + 4 <= is->size;) {
        uint32_t len = ld::u32_load(is->data + off);

        if (len == 0xffffffffu) {
            ld::error_report(
                ctx,
                "%s:(.eh_frame+0x%llx): 64-bit DWARF records are not supported",
                path, static_cast<unsigned long long>(off));
            free(v);
            return nullptr;
        }
        if (len == 0) /* a terminator */
            break;
        if (len < 4 || off + 4 + len > is->size) {
            ld::error_report(ctx, "%s:(.eh_frame+0x%llx): CIE/FDE too small",
                             path, static_cast<unsigned long long>(off));
            free(v);
            return nullptr;
        }
        uint32_t id = ld::u32_load(is->data + off + 4);
        ld::EhFrameRecord e = {.offset = static_cast<uint32_t>(off),
                               .size = len + 4,
                               .is_cie = id == 0};

        if (!e.is_cie) {
            if (id > off + 4) {
                ld::error_report(ctx,
                                 "%s:(.eh_frame+0x%llx): invalid CIE reference",
                                 path, static_cast<unsigned long long>(off));
                free(v);
                return nullptr;
            }
            e.cie_offset = static_cast<uint32_t>(off + 4 - id);
        }
        while (r < is->rela_count && is->rela[r].r_offset < off)
            r++;
        e.first_relocation = r;
        while (r < is->rela_count && is->rela[r].r_offset < off + e.size)
            r++;
        e.end_relocation = r;
        if (n == cap) {
            if (cap) {
                cap = 2 * cap;
            } else {
                cap = 16;
            }
            v = static_cast<ld::EhFrameRecord *>(realloc(v, cap * sizeof *v));
        }
        v[n++] = e;
        off += e.size;
    }
    for (uint32_t k = 1; k < is->rela_count; k++)
        if (is->rela[k].r_offset < is->rela[k - 1].r_offset) {
            ld::error_report(ctx, "%s:(.eh_frame): relocations are not sorted",
                             path);
            free(v);
            return nullptr;
        }
    *nrec = n;
    return v;
}

/* the input section relocation symbol y of object o is in, or LD_NONE */
VPRIV uint32_t relocation_symbol_input_section(ld::Context *ctx,
                                               const ld::Object *o, uint32_t y)
{
    if (y >= o->first_global_index) {
        const ld::GlobalSymbol *g =
            &ctx->symbols.globals[o->global_slots[y - o->first_global_index]];

        if (g->state == ld::LdSymbolStateObject) {
            return g->input_section;
        }
        return LD_NONE;
    }
    if (o->symbols[y].st_shndx && o->symbols[y].st_shndx < 0xff00) {
        return o->first_input_section + o->symbols[y].st_shndx;
    }
    return LD_NONE;
}

static bool eh_frame_piece_is_live(ld::Context *ctx, uint32_t s)
{
    return s != LD_NONE &&
           ctx->inputs.sections.v[s].kind != ld::LdSectionKindNone &&
           !ctx->inputs.sections.v[s].dropped &&
           ctx->inputs.sections.v[s].output_section !=
               LD_OUTPUT_SECTION_DISCARD;
}

/* a CIE's identity: its bytes and its relocations (type, place, addend, target) */
static bool eh_frame_cie_is_same(ld::Context *ctx, uint32_t sa,
                                 const ld::EhFrameRecord *a, uint32_t sb,
                                 const ld::EhFrameRecord *b)
{
    const ld::InputSection *x = &ctx->inputs.sections.v[sa],
                           *y = &ctx->inputs.sections.v[sb];
    const ld::Object *ox = ctx->inputs.objects.v[x->object],
                     *oy = ctx->inputs.objects.v[y->object];

    if (a->size != b->size ||
        a->end_relocation - a->first_relocation !=
            b->end_relocation - b->first_relocation ||
        memcmp(x->data + a->offset, y->data + b->offset, a->size))
        return false;
    for (uint32_t k = 0; k < a->end_relocation - a->first_relocation; k++) {
        const ld::ElfRela *p = &x->rela[a->first_relocation + k],
                          *q = &y->rela[b->first_relocation + k];
        uint32_t py = p->r_info >> 32, qy = q->r_info >> 32;

        if (static_cast<uint32_t>(p->r_info) !=
                static_cast<uint32_t>(q->r_info) ||
            p->r_addend != q->r_addend ||
            p->r_offset - a->offset != q->r_offset - b->offset)
            return false;
        bool pg = py >= ox->first_global_index,
             qg = qy >= oy->first_global_index;

        if (pg != qg)
            return false;
        if (pg ? ox->global_slots[py - ox->first_global_index] !=
                     oy->global_slots[qy - oy->first_global_index]
               : (x->object != y->object || py != qy))
            return false;
    }
    return true;
}

/* a record as an input section of its own */
static uint32_t eh_frame_record_section_make(ld::Context *ctx, uint32_t si,
                                             const ld::EhFrameRecord *e)
{
    ld::InputSection src = ctx->inputs.sections.v[si];
    uint32_t p = ld::input_section_create(
        ctx, src.name, ld::LdSectionKindNormal, src.type, src.flags, 1);
    ld::InputSection *is = &ctx->inputs.sections.v[p];
    auto *rl = static_cast<ld::ElfRela *>(
        e->end_relocation > e->first_relocation
            ? ld::region_alloc((e->end_relocation - e->first_relocation) *
                               sizeof(ld::ElfRela))
            : nullptr);

    for (uint32_t k = e->first_relocation; k < e->end_relocation; k++) {
        rl[k - e->first_relocation] = src.rela[k];
        rl[k - e->first_relocation].r_offset -= e->offset;
    }
    is->object = src.object;
    is->section_header_index = src.section_header_index;
    is->input_description = src.input_description;
    is->data = src.data + e->offset;
    is->size = e->size;
    is->rela = rl;
    is->rela_count = e->end_relocation - e->first_relocation;
    return p;
}

/*
 * The .eh_frame inputs of each input section description become records,
 * placed where the first of them was: a CIE once per identity, in the order
 * of first use by a live FDE, each followed by its FDEs; an FDE is kept when
 * the section its first relocation names is live (lld's isFdeLive), and a
 * CIE without FDEs is dropped (lld's EhFrameSection::addRecords/finalize).
 */
VPRIV void eh_frame_merge(ld::Context *ctx)
{
    for (uint32_t d = 0; d < ctx->script.input_descriptions.n; d++) {
        ld::InputSectionDescription *id = &ctx->script.input_descriptions.v[d];
        uint32_t first = LD_NONE;

        for (uint32_t k = 0; k < id->sections.n && first == LD_NONE; k++)
            if (ld::eh_frame_is_input(
                    ctx, &ctx->inputs.sections.v[id->sections.v[k]]))
                first = k;
        if (first == LD_NONE)
            continue;
        /* CIE records: (section, record, its FDE pieces) */
        struct Cie {
            uint32_t sec;
            ld::EhFrameRecord rec;
            VVEC(uint32_t) fdes;
        } *cies = nullptr;
        uint32_t ncie = 0, capc = 0;
        VVEC(uint32_t) rest = {.v = nullptr};

        for (auto section : id->sections) {
            uint32_t si = section;

            if (!ld::eh_frame_is_input(ctx, &ctx->inputs.sections.v[si])) {
                VVEC_PUSH(rest, si, ld::region_alloc);
                continue;
            }
            uint32_t nrec = 0;
            ld::EhFrameRecord *rec = ld::eh_frame_records_split(ctx, si, &nrec);

            /* replaced by its records: the start is set below (crtbeginT.o's
               is empty, and __EH_FRAME_BEGIN__ of it still is the start) */
            ctx->inputs.sections.v[si].eh_frame_start = UINT32_MAX;
            if (!rec) {
                ctx->inputs.sections.v[si].kind = ld::LdSectionKindNone;
                continue;
            }
            const ld::Object *o =
                ctx->inputs.objects.v[ctx->inputs.sections.v[si].object];
            /* the CIE the last FDE named and its merged entry: an object's FDEs mostly
               share one, and a scan of the records per FDE was quadratic in the FDEs of
               an object (most of section assignment when linking V8) */
            const ld::EhFrameRecord *last_ce = nullptr;
            uint32_t last_c = 0;

            for (const auto &record : common::vspan(rec, nrec)) {
                if (record.is_cie)
                    continue;
                const ld::InputSection *is = &ctx->inputs.sections.v[si];

                if (record.first_relocation == record.end_relocation ||
                    !ld::eh_frame_piece_is_live(
                        ctx,
                        ld::relocation_symbol_input_section(
                            ctx, o,
                            is->rela[record.first_relocation].r_info >> 32)))
                    continue; /* lld: an FDE without a live target */
                if (!last_ce || last_ce->offset != record.cie_offset) {
                    const ld::EhFrameRecord *ce = nullptr;

                    for (const auto &entry : common::vspan(rec, nrec))
                        if (entry.is_cie && entry.offset == record.cie_offset)
                            ce = &entry;
                    if (!ce) {
                        ld::error_report(
                            ctx, "%s:(.eh_frame+0x%x): invalid CIE reference",
                            o->path, record.offset);
                        continue;
                    }
                    uint32_t c = 0;

                    while (c < ncie &&
                           !ld::eh_frame_cie_is_same(ctx, cies[c].sec,
                                                     &cies[c].rec, si, ce))
                        c++;
                    if (c == ncie) {
                        if (ncie == capc) {
                            if (capc) {
                                capc = 2 * capc;
                            } else {
                                capc = 8;
                            }
                            cies = static_cast<Cie *>(
                                realloc(cies, capc * sizeof *cies));
                        }
                        cies[ncie++] =
                            VCC_LITERAL(struct Cie, .sec = si, .rec = *ce);
                    }
                    last_ce = ce;
                    last_c = c;
                }
                uint32_t p = ld::eh_frame_record_section_make(ctx, si, &record);

                VVEC_PUSH(cies[last_c].fdes, p, ld::region_alloc);
            }
            free(rec);
            ctx->inputs.sections.v[si].kind =
                ld::LdSectionKindNone; /* replaced by its records */
        }
        /* the records in place of the first .eh_frame input */
        VVEC(uint32_t) out = {.v = nullptr};

        for (uint32_t k = 0; k < first; k++)
            VVEC_PUSH(out, rest.v[k], ld::region_alloc);
        uint32_t out0 = out.n;

        for (uint32_t c = 0; c < ncie; c++) {
            uint32_t cp = ld::eh_frame_record_section_make(ctx, cies[c].sec,
                                                           &cies[c].rec);

            VVEC_PUSH(out, cp, ld::region_alloc);
            for (uint32_t f = 0; f < cies[c].fdes.n; f++) {
                ctx->inputs.sections.v[cies[c].fdes.v[f]].eh_frame_cie_piece =
                    cp + 1;
                VVEC_PUSH(out, cies[c].fdes.v[f], ld::region_alloc);
                VVEC_PUSH(ctx->layout.eh_frame_fdes, cies[c].fdes.v[f],
                          ld::region_alloc);
            }
        }
        {
            /* lld: a zero-length CIE as the terminator glibc expects; the section word aligned */
            static std::array<const uint8_t, 4> zero4 = {0};
            ld::EhFrameRecord t = {.size = 4};
            uint32_t tp = ld::eh_frame_record_section_make(
                ctx, id->sections.v[first], &t);

            ctx->inputs.sections.v[tp].data = zero4.data();
            ctx->inputs.sections.v[tp].rela_count = 0;
            VVEC_PUSH(out, tp, ld::region_alloc);
            ctx->inputs.sections.v[out.v[out0]].alignment = 8;
        }
        for (uint32_t k = first; k < rest.n; k++)
            VVEC_PUSH(out, rest.v[k], ld::region_alloc);
        /* a reference to the input section itself (crtbeginT.o's __EH_FRAME_BEGIN__) is to the start of its records */
        for (auto section : id->sections)
            if (ctx->inputs.sections.v[section].eh_frame_start == UINT32_MAX)
                ctx->inputs.sections.v[section].eh_frame_start =
                    out.v[out0] + 1;
        id = &ctx->script.input_descriptions.v[d];
        id->sections.v = out.v;
        id->sections.n = out.n;
        id->sections.cap = out.cap;
        free(cies);
    }
}

} // namespace ld
