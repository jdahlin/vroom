/* Turning an object's section headers into input sections, and dropping .note.gnu.property. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

static bool section_header_is_content(const ld::elf_section_header *s)
{
    switch (s->sh_type) {
    case ld::SHT_PROGBITS:
    case ld::SHT_NOBITS:
    case ld::SHT_NOTE:
    case ld::SHT_INIT_ARRAY:
    case ld::SHT_FINI_ARRAY:
    case ld::SHT_PREINIT_ARRAY:
    case 0x70000001: /* SHT_X86_64_UNWIND: x86-64's .eh_frame */
        return true;
    default:
        return false;
    }
}

VPRIV void input_sections_fill(void *arg, size_t i)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects.v[i];
    if (!o->file_bytes)
        return;
    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::elf_section_header *h = &o->section_headers[s];
        ld::InputSection *is =
            &ctx->inputs.sections.v[o->first_input_section + s];
        is->object = o->index;
        is->section_header_index = s;
        is->output_section = LD_NONE;
        is->input_description = LD_NONE;
        is->auxiliary_index = LD_NONE;
        is->name = o->section_name_table + h->sh_name;
        if (h->sh_type == ld::SHT_RELA) {
            if (h->sh_info < o->section_header_count) {
                ld::InputSection *t =
                    &ctx->inputs.sections
                         .v[o->first_input_section + h->sh_info];
                t->rela = reinterpret_cast<const ld::elf_rela *>(o->file_bytes +
                                                                 h->sh_offset);
                t->rela_count =
                    static_cast<uint32_t>(h->sh_size / sizeof(ld::elf_rela));
            }
            continue;
        }
        if (h->sh_type == ld::SHT_REL) {
            ld::error_report(ctx, "%s: SHT_REL not supported", o->path);
            continue;
        }
        if (!ld::section_header_is_content(h) ||
            (h->sh_flags & ld::SHF_EXCLUDE && !ctx->options.relocatable))
            continue;
        if (ctx->options.strip_debug && !(h->sh_flags & ld::SHF_ALLOC) &&
            !strncmp(is->name, ".debug", 6))
            continue;
        is->kind = ld::LD_SECTION_KIND_NORMAL;
        if (h->sh_type == ld::SHT_NOBITS) {
            is->data = nullptr;
        } else {
            is->data = o->file_bytes + h->sh_offset;
        }
        is->size = h->sh_size;
        is->flags = h->sh_flags & ~static_cast<uint64_t>(ld::SHF_GROUP);
        is->type = h->sh_type;
        if (h->sh_addralign) {
            is->alignment = static_cast<uint32_t>(h->sh_addralign);
        } else {
            is->alignment = 1;
        }
        is->entry_size = static_cast<uint32_t>(h->sh_entsize);
        if (!ctx->options.relocatable && (h->sh_flags & ld::SHF_MERGE) &&
            h->sh_size && h->sh_entsize) {
            if (h->sh_size % h->sh_entsize)
                ld::error_report(ctx,
                                 "%s:(%s): SHF_MERGE section size must be a "
                                 "multiple of sh_entsize",
                                 o->path, is->name);
            if (h->sh_flags & ld::SHF_WRITE)
                ld::error_report(
                    ctx, "%s:(%s): writable SHF_MERGE section is not supported",
                    o->path, is->name);
            is->kind = ld::LD_SECTION_KIND_MERGE_INPUT;
        }
    }
}

/* .note.gnu.property: lld keeps one synthetic note holding the AND of every
 * input's FEATURE_1_AND (an input without the note counts as 0).  Only the
 * common case is done: when the AND is 0 every input note is dropped, as lld
 * emits none; otherwise the inputs stay as they are (TODO: the merged note) */
VPRIV void gnu_property_drop(ld::Context *ctx)
{
    uint32_t selected;
    if (ctx->inputs.x86) {
        selected = 0xc0000002u;
    } else {
        selected = 0xc0000000u;
    }
    const uint32_t want = selected; /* X86 / AARCH64 FEATURE_1_AND */
    uint32_t property_mask = ~0u;

    if (ctx->options.relocatable)
        return;
    for (uint32_t i = 0; i < ctx->inputs.objects.n && property_mask; i++) {
        ld::Object *o = ctx->inputs.objects.v[i];
        uint32_t f = 0;

        for (uint32_t s = 0; o->file_bytes && s < o->section_header_count;
             s++) {
            const ld::elf_section_header *h = &o->section_headers[s];

            if (h->sh_type != ld::SHT_NOTE ||
                strcmp(ctx->inputs.sections.v[o->first_input_section + s].name,
                       ".note.gnu.property"))
                continue;
            const uint8_t *p = o->file_bytes + h->sh_offset,
                          *e = p + h->sh_size;
            while (e - p >= 16) {
                uint32_t nn, dn, ty;
                memcpy(&nn, p, 4);
                memcpy(&dn, p + 4, 4);
                memcpy(&ty, p + 8, 4);
                const uint8_t *d = p + 12 + ((nn + 3) & ~3u), *de = d + dn;
                if (de > e || d > e)
                    break;
                for (const uint8_t *q = d; ty == 5 && de - q >= 8;) {
                    uint32_t pt, pz;
                    memcpy(&pt, q, 4);
                    memcpy(&pz, q + 4, 4);
                    if (pt == want && pz >= 4 && de - q >= 12)
                        memcpy(&f, q + 8, 4);
                    q += 8 + ((pz + 7) & ~7u);
                }
                p = d + ((dn + 7) & ~7u);
            }
        }
        property_mask &= f;
    }
    if (property_mask)
        return;
    for (auto object : ctx->inputs.objects) {
        ld::Object *o = object;

        for (uint32_t s = 0; o->file_bytes && s < o->section_header_count; s++)
            if (o->section_headers[s].sh_type == ld::SHT_NOTE &&
                !strcmp(ctx->inputs.sections.v[o->first_input_section + s].name,
                        ".note.gnu.property"))
                ctx->inputs.sections.v[o->first_input_section + s].kind =
                    ld::LD_SECTION_KIND_NONE;
    }
}

} // namespace ld
