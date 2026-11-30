/* Lazy archive members: which are extracted and in which order, as lld. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---- lazy archives: which members, in which order (as lld) ----
 * lld reads the inputs in order; an object's undefined (non-weak) reference to
 * a symbol a lazy member defines extracts that member at once (depth first,
 * the member is added to the files before its own symbols are read), and a
 * lazy archive's member is extracted when one of its definitions meets an
 * undefined non-weak reference already seen.  Only links with a non-whole
 * archive run this sequential pass. */

static ld::LazySymbol *lazy_symbol_find(ld::Context *ctx, const char *name)
{
    uint32_t len = static_cast<uint32_t>(strlen(name)),
             h = ld::name_hash(name, len);

    if (!ctx->inputs.lazy_symbols.v ||
        (ctx->inputs.lazy_symbols.n + 1) * 2 > ctx->inputs.lazy_symbols.mask) {
        uint32_t m;
        if (ctx->inputs.lazy_symbols.v) {
            m = (ctx->inputs.lazy_symbols.mask + 1) * 2;
        } else {
            m = 4096;
        }
        ld::LazySymbol *nv =
            static_cast<ld::LazySymbol *>(calloc(m, sizeof(ld::LazySymbol)));

        for (uint32_t k = 0;
             ctx->inputs.lazy_symbols.v && k <= ctx->inputs.lazy_symbols.mask;
             k++)
            if (ctx->inputs.lazy_symbols.v[k].name) {
                uint32_t j = ctx->inputs.lazy_symbols.v[k].hash & (m - 1);

                while (nv[j].name)
                    j = (j + 1) & (m - 1);
                nv[j] = ctx->inputs.lazy_symbols.v[k];
            }
        free(ctx->inputs.lazy_symbols.v);
        ctx->inputs.lazy_symbols.v = nv;
        ctx->inputs.lazy_symbols.mask = m - 1;
    }
    uint32_t j = h & ctx->inputs.lazy_symbols.mask;

    for (; ctx->inputs.lazy_symbols.v[j].name;
         j = (j + 1) & ctx->inputs.lazy_symbols.mask)
        if (ctx->inputs.lazy_symbols.v[j].hash == h &&
            ctx->inputs.lazy_symbols.v[j].length == len &&
            !memcmp(ctx->inputs.lazy_symbols.v[j].name, name, len))
            return &ctx->inputs.lazy_symbols.v[j];
    ctx->inputs.lazy_symbols.n++;
    ctx->inputs.lazy_symbols.v[j] =
        VCC_LITERAL(ld::LazySymbol, .name = name, .length = len, .hash = h);
    return &ctx->inputs.lazy_symbols.v[j];
}

/* the global symbols of a pending object (mapped and aligned here; NULL: not
 * a valid object, left to ld_object_parse to report) */
static const ld::elf_symbol *lazy_object_globals(ld::Context *ctx,
                                                 ld::PendingMember *p,
                                                 uint32_t *n, const char **str)
{
    if (!p->file_bytes) {
        p->file_bytes = ld::file_map(ctx, p->path, &p->size);
        if (!p->file_bytes)
            return nullptr;
    }
    if (reinterpret_cast<uintptr_t>(p->file_bytes) & 7) {
        uint8_t *c = static_cast<uint8_t *>(ld::region_alloc(p->size));

        memcpy(c, p->file_bytes, p->size);
        p->file_bytes = c;
    }
    const ld::elf_file_header *eh =
        reinterpret_cast<const ld::elf_file_header *>(p->file_bytes);

    if (p->size < sizeof(ld::elf_file_header) ||
        memcmp(eh->e_ident, "\177ELF\2\1", 6))
        return nullptr;
    ld::Object o = {
        .path = p->path, .file_bytes = p->file_bytes, .size = p->size};
    ctx->inputs.quiet = true; /* ld_object_parse reports */
    bool ok = ld::object_is_valid(ctx, &o, eh);

    ctx->inputs.quiet = false;
    if (!ok)
        return nullptr;
    for (auto &section_header :
         common::vspan(o.section_headers, o.section_header_count))
        if (section_header.sh_type == ld::SHT_SYMTAB) {
            const ld::elf_symbol *y = reinterpret_cast<const ld::elf_symbol *>(
                o.file_bytes + section_header.sh_offset);

            *n = static_cast<uint32_t>(section_header.sh_size /
                                           sizeof(ld::elf_symbol) -
                                       section_header.sh_info);
            *str = reinterpret_cast<const char *>(o.file_bytes) +
                   o.section_headers[section_header.sh_link].sh_offset;
            return y + section_header.sh_info;
        }
    *n = 0;
    return nullptr;
}

static void lazy_member_extract(ld::Context *ctx, uint32_t c);

VPRIV void lazy_object_add(ld::Context *ctx, ld::PendingMember p)
{
    uint32_t n = 0;
    const char *str;
    VVEC_PUSH(ctx->inputs.lazy_order, p, ld::region_alloc);
    ld::PendingMember *q =
        &ctx->inputs.lazy_order.v[ctx->inputs.lazy_order.n - 1];
    const ld::elf_symbol *y = ld::lazy_object_globals(ctx, q, &n, &str);

    for (uint32_t k = 0; y && k < n; k++) {
        ld::LazySymbol *l = ld::lazy_symbol_find(ctx, str + y[k].st_name);
        bool weak = y[k].st_info >> 4 == ld::STB_WEAK;

        if (y[k].st_shndx != ld::SHN_UNDEF)
            l->state = ld::LD_LAZY_SYMBOL_DEFINED;
        else if (l->state == ld::LD_LAZY_SYMBOL_LAZY) {
            if (!weak)
                ld::lazy_member_extract(ctx, l->candidate);
        } else if (l->state == ld::LD_LAZY_SYMBOL_NONE ||
                   l->state == ld::LD_LAZY_SYMBOL_WEAK_REFERENCE) {
            if (weak) {
                if (l->state == ld::LD_LAZY_SYMBOL_NONE) {
                    l->state = ld::LD_LAZY_SYMBOL_WEAK_REFERENCE;
                }
            } else {
                l->state = ld::LD_LAZY_SYMBOL_UNDEFINED;
            }
        }
    }
}

static void lazy_member_extract(ld::Context *ctx, uint32_t c)
{
    if (ctx->inputs.lazy_taken.v[c])
        return;
    ctx->inputs.lazy_taken.v[c] = 1;
    ld::lazy_object_add(ctx, ctx->inputs.lazy_candidates.v[c]);
}

VPRIV void lazy_archive_process(ld::Context *ctx, uint32_t c0, uint32_t c1)
{
    for (uint32_t c = c0; c < c1; c++) {
        uint32_t n = 0;
        const char *str;
        const ld::elf_symbol *y = ld::lazy_object_globals(
            ctx, &ctx->inputs.lazy_candidates.v[c], &n, &str);

        for (uint32_t k = 0; y && k < n && !ctx->inputs.lazy_taken.v[c]; k++) {
            if (y[k].st_shndx == ld::SHN_UNDEF)
                continue;
            ld::LazySymbol *l = ld::lazy_symbol_find(ctx, str + y[k].st_name);

            if (l->state == ld::LD_LAZY_SYMBOL_UNDEFINED)
                ld::lazy_member_extract(ctx, c);
            else if (l->state == ld::LD_LAZY_SYMBOL_NONE ||
                     l->state == ld::LD_LAZY_SYMBOL_WEAK_REFERENCE) {
                l->state = ld::LD_LAZY_SYMBOL_LAZY;
                l->candidate = c;
            }
        }
    }
}

VPRIV void lazy_dso_add(ld::Context *ctx, uint32_t d)
{
    const ld::Dso *so = ctx->dso.dsos.v[d];
    for (uint32_t k = 1; k < so->ndsym; k++)
        if (ld::dso_sym_def(so, k)) {
            ld::LazySymbol *l =
                ld::lazy_symbol_find(ctx, so->dstr + so->dsym[k].st_name);
            if (l->state != ld::LD_LAZY_SYMBOL_LAZY)
                l->state = ld::LD_LAZY_SYMBOL_DEFINED;
        }
}

} // namespace ld
