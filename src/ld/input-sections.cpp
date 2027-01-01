/* Turning an object's section headers into input sections, and merging .note.gnu.property. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

static bool section_header_is_content(const ld::ElfSectionHeader *s)
{
    switch (s->sh_type) {
    case ld::ShtProgbits:
    case ld::ShtNobits:
    case ld::ShtNote:
    case ld::ShtInitArray:
    case ld::ShtFiniArray:
    case ld::ShtPreinitArray:
    case 0x70000001: /* SHT_X86_64_UNWIND: x86-64's .eh_frame */
        return true;
    default:
        return false;
    }
}

void input_sections_fill(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects[i];
    if (!o->file_bytes)
        return;
    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::ElfSectionHeader *h = &o->section_headers[s];
        ld::InputSection *is =
            &ctx->inputs.sections[o->first_input_section + s];
        is->object = o->index;
        is->section_header_index = s;
        is->output_section = LD_NONE;
        is->input_description = LD_NONE;
        is->auxiliary_index = LD_NONE;
        is->name = o->section_name_table + h->sh_name;
        if (h->sh_type == ld::ShtRela) {
            if (h->sh_info < o->section_header_count) {
                ld::InputSection *t =
                    &ctx->inputs.sections[o->first_input_section + h->sh_info];
                t->rela = reinterpret_cast<const ld::ElfRela *>(o->file_bytes +
                                                                h->sh_offset);
                t->rela_count =
                    static_cast<uint32_t>(h->sh_size / sizeof(ld::ElfRela));
            }
            continue;
        }
        if (h->sh_type == ld::ShtRel) {
            ld::error_report(ctx, "%s: SHT_REL not supported", o->path);
            continue;
        }
        if (!ld::section_header_is_content(h) ||
            (h->sh_flags & ld::ShfExclude && !ctx->options.relocatable))
            continue;
        if (ctx->options.strip_debug && !(h->sh_flags & ld::ShfAlloc) &&
            !strncmp(is->name, ".debug", 6))
            continue;
        is->kind = ld::LdSectionKindNormal;
        if (h->sh_type == ld::ShtNobits) {
            is->data = nullptr;
        } else {
            is->data = o->file_bytes + h->sh_offset;
        }
        is->size = h->sh_size;
        is->flags = h->sh_flags & ~static_cast<uint64_t>(ld::ShfGroup);
        is->type = h->sh_type;
        if (h->sh_addralign) {
            is->alignment = static_cast<uint32_t>(h->sh_addralign);
        } else {
            is->alignment = 1;
        }
        is->entry_size = static_cast<uint32_t>(h->sh_entsize);
        if (!ctx->options.relocatable && (h->sh_flags & ld::ShfMerge) &&
            h->sh_size && h->sh_entsize) {
            if (h->sh_size % h->sh_entsize)
                ld::error_report(ctx,
                                 "%s:(%s): SHF_MERGE section size must be a "
                                 "multiple of sh_entsize",
                                 o->path, is->name);
            if (h->sh_flags & ld::ShfWrite)
                ld::error_report(
                    ctx, "%s:(%s): writable SHF_MERGE section is not supported",
                    o->path, is->name);
            is->kind = ld::LdSectionKindMergeInput;
        }
    }
}

/* .note.gnu.property: as lld, one note with the AND of every input's
 * FEATURE_1_AND (an input without the note counts as 0), and none when that is
 * 0: a program is ready for shadow stacks only when all of it is */
void gnu_property_drop(ld::Context *ctx)
{
    uint32_t selected = 0;
    if (ctx->inputs.x86) {
        selected = 0xc0000002u;
    } else {
        selected = 0xc0000000u;
    }
    const uint32_t want = selected; /* X86 / AARCH64 FEATURE_1_AND */
    uint32_t property_mask = ~0u;

    if (ctx->options.relocatable)
        return;
    for (uint32_t i = 0; i < ctx->inputs.objects.size() && property_mask; i++) {
        ld::Object *o = ctx->inputs.objects[i];
        uint32_t f = 0;

        for (uint32_t s = 0; o->file_bytes && s < o->section_header_count;
             s++) {
            const ld::ElfSectionHeader *h = &o->section_headers[s];

            if (h->sh_type != ld::ShtNote ||
                strcmp(ctx->inputs.sections[o->first_input_section + s].name,
                       ".note.gnu.property"))
                continue;
            const uint8_t *p = o->file_bytes + h->sh_offset,
                          *e = p + h->sh_size;
            while (e - p >= 16) {
                uint32_t nn = 0, dn = 0, ty = 0;
                memcpy(&nn, p, 4);
                memcpy(&dn, p + 4, 4);
                memcpy(&ty, p + 8, 4);
                const uint8_t *d = p + 12 + ((nn + 3) & ~3u), *de = d + dn;
                if (de > e || d > e)
                    break;
                for (const uint8_t *q = d; ty == 5 && de - q >= 8;) {
                    uint32_t pt = 0, pz = 0;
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
    /* (a note's header and name, the property's type and size, its word) */
    const std::array<uint32_t, 8> words = {
        4, 16, 5, 0x00554e47, want, 4, property_mask, 0};
    bool is_kept = false;
    for (auto *object : ctx->inputs.objects) {
        ld::Object *o = object;

        for (uint32_t s = 0; o->file_bytes && s < o->section_header_count;
             s++) {
            ld::InputSection &in =
                ctx->inputs.sections[o->first_input_section + s];
            if (o->section_headers[s].sh_type != ld::ShtNote ||
                strcmp(in.name, ".note.gnu.property"))
                continue;
            if (!property_mask || is_kept) {
                in.kind = ld::LdSectionKindNone;
                continue;
            }
            auto *merged =
                static_cast<uint8_t *>(ld::region_alloc(sizeof words));
            memcpy(merged, words.data(), sizeof words);
            in.data = merged;
            in.size = sizeof words;
            in.alignment = 8;
            is_kept = true;
        }
    }
}

} // namespace ld

} // extern "C++"
