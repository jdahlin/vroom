/* Lazy archive members: which are extracted and in which order, as lld. */
module;

#include "common/bytes.h"
#include <bit>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---- lazy archives: which members, in which order (as lld) ----
 * lld reads the inputs in order; an object's undefined (non-weak) reference to
 * a symbol a lazy member defines extracts that member at once (depth first,
 * the member is added to the files before its own symbols are read), and a
 * lazy archive's member is extracted when one of its definitions meets an
 * undefined non-weak reference already seen.  Only links with a non-whole
 * archive run this sequential pass. */

/* the global symbols of a pending object (mapped and aligned here; NULL: not
 * a valid object, left to ld_object_parse to report) */
static const ld::ElfSymbol *lazy_object_globals(ld::Context *ctx,
                                                ld::PendingMember *p,
                                                uint32_t *n, const char **str)
{
    if (!p->file_bytes) {
        p->file_bytes = ld::file_map(ctx, p->path, &p->size);
        if (!p->file_bytes)
            return nullptr;
    }
    if (std::bit_cast<uintptr_t>(p->file_bytes) & 7) {
        auto *c = static_cast<uint8_t *>(ld::region_alloc(p->size));

        memcpy(c, p->file_bytes, p->size);
        p->file_bytes = c;
    }
    const auto *eh = common::object_at<const ld::ElfFileHeader>(p->file_bytes);

    if (p->size < sizeof(ld::ElfFileHeader) ||
        memcmp(eh->e_ident.data(), "\177ELF\2\1", 6))
        return nullptr;
    ld::Object o = {
        .path = p->path, .file_bytes = p->file_bytes, .size = p->size};
    ctx->inputs.quiet = true; /* ld_object_parse reports */
    bool ok = ld::object_is_valid(ctx, &o, eh);

    ctx->inputs.quiet = false;
    if (!ok)
        return nullptr;
    for (const auto &section_header :
         common::vspan(o.section_headers, o.section_header_count))
        if (section_header.sh_type == ld::ShtSymtab) {
            const auto *y = common::object_at<const ld::ElfSymbol>(
                o.file_bytes + section_header.sh_offset);

            *n = static_cast<uint32_t>(section_header.sh_size /
                                           sizeof(ld::ElfSymbol) -
                                       section_header.sh_info);
            *str = common::object_at<const char>(o.file_bytes) +
                   o.section_headers[section_header.sh_link].sh_offset;
            return y + section_header.sh_info;
        }
    *n = 0;
    return nullptr;
}

static void lazy_member_extract(ld::Context *ctx, uint32_t c);

/* lld Symbol::resolve(Undefined) for an object's reference */
static void lazy_object_reference(ld::Context *ctx, ld::LazySymbol *l,
                                  bool weak, bool restricted)
{
    bool first = !l->referenced;
    l->referenced = true;
    l->restricted |= restricted;
    if (l->state == ld::LdLazySymbolNone ||
        (l->state == ld::LdLazySymbolShared && restricted)) {
        l->state = ld::LdLazySymbolUndefined;
        l->weak = weak;
    } else if (l->state == ld::LdLazySymbolUndefined) {
        /* weak when every object's reference is, whatever the shared objects' are */
        if (!weak || first)
            l->weak = weak;
    } else if (l->state == ld::LdLazySymbolLazy && !weak)
        ld::lazy_member_extract(ctx, l->candidate);
}

/* a non-weak reference that no object has: --wrap's */
void lazy_name_reference(ld::Context *ctx, const char *name)
{
    ld::lazy_object_reference(
        ctx, &ctx->inputs.lazy_symbols[ld::name_key(name)], false, false);
}

/* the definitions first, as lld: a member that a reference extracts may need them */
void lazy_object_add(ld::Context *ctx, ld::PendingMember p)
{
    uint32_t n = 0;
    const char *str = nullptr;
    ctx->inputs.lazy_order.push_back(p);
    ld::PendingMember *q =
        &ctx->inputs.lazy_order[ctx->inputs.lazy_order.size() - 1];
    const ld::ElfSymbol *y = ld::lazy_object_globals(ctx, q, &n, &str);

    for (uint32_t k = 0; y && k < n; k++)
        if (y[k].st_shndx != ld::ShnUndef)
            ctx->inputs
                .lazy_symbols[ld::name_key(
                    ld::resolved_name(ctx, str + y[k].st_name))]
                .state = ld::LdLazySymbolDefined;
    for (uint32_t k = 0; y && k < n; k++)
        if (y[k].st_shndx == ld::ShnUndef)
            ld::lazy_object_reference(
                ctx,
                &ctx->inputs.lazy_symbols[ld::name_key(
                    ld::resolved_name(ctx, str + y[k].st_name))],
                y[k].st_info >> 4 == ld::StbWeak,
                (y[k].st_other & 3) != ld::StvDefault);
}

static void lazy_member_extract(ld::Context *ctx, uint32_t c)
{
    if (ctx->inputs.lazy_taken[c])
        return;
    ctx->inputs.lazy_taken[c] = 1;
    ld::lazy_object_add(ctx, ctx->inputs.lazy_candidates[c]);
}

void lazy_archive_process(ld::Context *ctx, uint32_t c0, uint32_t c1)
{
    for (uint32_t c = c0; c < c1; c++)
        if (ctx->inputs.lazy_candidates[c].is_needed)
            ld::lazy_member_extract(ctx, c);
    for (uint32_t c = c0; c < c1; c++) {
        uint32_t n = 0;
        const char *str = nullptr;
        const ld::ElfSymbol *y = ld::lazy_object_globals(
            ctx, &ctx->inputs.lazy_candidates[c], &n, &str);

        for (uint32_t k = 0; y && k < n && !ctx->inputs.lazy_taken[c]; k++) {
            if (y[k].st_shndx == ld::ShnUndef)
                continue;
            ld::LazySymbol *l = &ctx->inputs.lazy_symbols[ld::name_key(
                ld::resolved_name(ctx, str + y[k].st_name))];

            if (l->state == ld::LdLazySymbolUndefined && !l->weak)
                ld::lazy_member_extract(ctx, c);
            else if (l->state == ld::LdLazySymbolNone ||
                     l->state == ld::LdLazySymbolUndefined) {
                l->state = ld::LdLazySymbolLazy;
                l->candidate = c;
            }
        }
    }
}

void lazy_dso_add(ld::Context *ctx, uint32_t d)
{
    const ld::Dso *so = ctx->dso.dsos[d];
    for (uint32_t k = 1; k < so->ndsym; k++) {
        bool reference = ld::dso_sym_undefined(so, k);
        if (!reference && !ld::dso_sym_def(so, k))
            continue;
        ld::LazySymbol *l =
            &ctx->inputs
                 .lazy_symbols[ld::name_key(so->dstr + so->dsym[k].st_name)];
        if (!reference) {
            /* it takes the place of an archive's that nothing has asked for */
            if (l->state != ld::LdLazySymbolDefined && !l->restricted)
                l->state = ld::LdLazySymbolShared;
            continue;
        }
        bool weak = so->dsym[k].st_info >> 4 == ld::StbWeak;
        /* (a reference already there keeps its binding) */
        if (l->state == ld::LdLazySymbolNone) {
            l->state = ld::LdLazySymbolUndefined;
            l->weak = weak;
        } else if (l->state == ld::LdLazySymbolLazy && !weak)
            ld::lazy_member_extract(ctx, l->candidate);
    }
}

} // namespace ld

} // extern "C++"
