/* The header size, the input-section-name cache, committing sections to output sections, and lld's orphan section ranking. */
#include <bit>

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- layout ---------------- */

VPRIV uint64_t headers_size(ld::Context *ctx)
{
    uint64_t selected;
    if (ctx->script.has_phdrs) {
        selected = ctx->script.segments.n;
    } else if (ctx->dyn.deflayout) {
        selected = ctx->dyn.def_nph;
    } else {
        selected = ctx->layout.program_headers.n;
    }
    return sizeof(ld::elf_file_header) +
           static_cast<uint64_t>(selected) * sizeof(ld::elf_program_header);
}

/* ---------------- section assignment ---------------- */

/* the input-section-name cache (ld_layout.name_cache): grown at half full, an
   -ffunction-sections link has about as many names as sections */
static void name_cache_grow(ld::Context *ctx)
{
    uint32_t ncap = (ctx->layout.name_cache_mask + 1) * 2;
    ld::NameCacheEntry *nc =
        static_cast<ld::NameCacheEntry *>(ld::region_alloc(ncap * sizeof *nc));

    memset(nc, 0, ncap * sizeof *nc);
    for (uint32_t i = 0; i <= ctx->layout.name_cache_mask; i++)
        if (ctx->layout.name_cache[i].name) {
            uint32_t j = ctx->layout.name_cache[i].hash & (ncap - 1);

            while (nc[j].name)
                j = (j + 1) & (ncap - 1);
            nc[j] = ctx->layout.name_cache[i];
        }
    ctx->layout.name_cache = nc;
    ctx->layout.name_cache_mask = ncap - 1;
}

VPRIV uint32_t input_section_description_match(ld::Context *ctx,
                                               const char *name)
{
    size_t n = strlen(name);
    uint32_t h = ld::name_hash(name, n);
    uint32_t j = h & ctx->layout.name_cache_mask;
    while (ctx->layout.name_cache[j].name) {
        if (ctx->layout.name_cache[j].hash == h &&
            !strcmp(ctx->layout.name_cache[j].name, name))
            return ctx->layout.name_cache[j].input_description;
        j = (j + 1) & ctx->layout.name_cache_mask;
    }
    uint32_t res = LD_NONE;
    for (uint32_t i = 0; i < ctx->script.commands.n && res == LD_NONE; i++) {
        ld::Command *c = &ctx->script.commands.v[i];
        if (c->kind != ld::LD_COMMAND_OUTPUT_SECTION)
            continue;
        ld::OutputSection *os = &ctx->script.sections.v[c->index];
        for (uint32_t k = 0; k < os->commands.n && res == LD_NONE; k++) {
            ld::Command *cc = &os->commands.v[k];
            if (cc->kind != ld::LD_COMMAND_INPUT_SECTION_DESCRIPTION)
                continue;
            ld::InputSectionDescription *d =
                &ctx->script.input_descriptions.v[cc->index];
            for (const auto &pattern :
                 common::vspan(d->patterns, d->pattern_count))
                if (ld::pattern_match(&pattern, name)) {
                    res = cc->index;
                    break;
                }
        }
    }
    ctx->layout.name_cache[j] = VCC_LITERAL(
        ld::NameCacheEntry, .name = name, .hash = h, .input_description = res);
    if (++ctx->layout.name_cache_count * 2 > ctx->layout.name_cache_mask + 1)
        ld::name_cache_grow(ctx);
    return res;
}

/* input section ids sorted by a key taken from the context first, so that the
   comparator needs no context; ties by id, so the order is total (stable) */
struct SectionSortEntry {
    uint64_t key;
    const char *name;
    uint32_t section;
};

static int section_sort_entry_cmp(const void *a, const void *b)
{
    const ld::SectionSortEntry *x =
                                   static_cast<const ld::SectionSortEntry *>(a),
                               *y =
                                   static_cast<const ld::SectionSortEntry *>(b);
    if (x->name || y->name) {
        int c = strcmp(x->name, y->name);
        if (c)
            return c;
    }
    if (x->key != y->key) {
        if (x->key < y->key) {
            return -1;
        } else {
            return 1;
        }
    }
    return (x->section > y->section) - (x->section < y->section);
}

VPRIV void section_ids_sort(ld::Context *ctx, uint32_t *ids, uint32_t n,
                            int order)
{
    if (n < 2)
        return;
    ld::SectionSortEntry *t = static_cast<ld::SectionSortEntry *>(
        ld::region_alloc(static_cast<uint64_t>(n) * sizeof *t));
    for (uint32_t i = 0; i < n; i++) {
        const ld::InputSection *is = &ctx->inputs.sections.v[ids[i]];
        t[i] = VCC_LITERAL(ld::SectionSortEntry, .section = ids[i]);
        if (order == ld::LD_SECTION_ORDER_NAME)
            t[i].name = is->name;
        else if (order == ld::LD_SECTION_ORDER_ALIGNMENT_DESCENDING)
            t[i].key = UINT32_MAX - is->alignment;
        else
            t[i].key = ld::input_section_address(ctx, ids[i], 0);
    }
    qsort(t, n, sizeof *t, ld::section_sort_entry_cmp);
    for (uint32_t i = 0; i < n; i++)
        ids[i] = t[i].section;
}

VPRIV void section_commit(ld::Context *ctx, ld::OutputSection *os,
                          ld::InputSection *is)
{
    if (os->type != is->type) {
        if (!os->has_input) /* (lld's .eh_frame is PROGBITS, x86-64's input too) */
        {
            if (is->type == 0x70000001 && !ctx->options.relocatable) {
                os->type = ld::SHT_PROGBITS;
            } else {
                os->type = is->type;
            }
        } else if (os->type != ld::SHT_NOBITS || is->type != ld::SHT_NOBITS)
            os->type = ld::SHT_PROGBITS;
    }
    if (!os->has_input) {
        os->has_input = true;
        os->entry_size = is->entry_size;
        os->flags = is->flags;
    } else {
        if (os->entry_size != is->entry_size)
            os->entry_size = 0;
        os->flags |= is->flags;
    }
    if (os->not_allocated)
        os->flags &= ~static_cast<uint64_t>(ld::SHF_ALLOC);
    if (is->alignment > os->address_alignment)
        os->address_alignment = is->alignment;
}

/* lld's getSectionRank bits that order allocated sections: read-only, code,
 * then writable with RELRO (TLS first) before the rest and bss last; -1 for
 * non-allocated.  Orphans go next to the section whose rank shares the most
 * leading bits (lld getRankProximity) */
enum {
    LD_ORPHAN_RANK_WRITE = 1 << 14,
    LD_ORPHAN_RANK_EXECUTE = 1 << 12,
    LD_ORPHAN_RANK_READ_ONLY_DATA = 1 << 11,
    LD_ORPHAN_RANK_NOT_RELRO = 1 << 9,
    LD_ORPHAN_RANK_NOT_TLS = 1 << 8,
    LD_ORPHAN_RANK_BSS = 1 << 7
};
VPRIV int orphan_section_rank(ld::Context *ctx, uint64_t flags, uint32_t type,
                              const char *name)
{
    int r;

    if (!(flags & ld::SHF_ALLOC))
        return -1;
    if ((flags & ld::SHF_WRITE)) {
        r = ld::LD_ORPHAN_RANK_WRITE;
    } else if ((flags & ld::SHF_EXECINSTR)) {
        r = ld::LD_ORPHAN_RANK_EXECUTE;
    } else {
        r = ld::LD_ORPHAN_RANK_READ_ONLY_DATA;
    }
    bool relro = (flags & ld::SHF_WRITE) &&
                 ((flags & ld::SHF_TLS) || type == ld::SHT_INIT_ARRAY ||
                  type == ld::SHT_FINI_ARRAY || type == ld::SHT_PREINIT_ARRAY ||
                  !strcmp(name, ".got") || !strcmp(name, ".data.rel.ro") ||
                  !strcmp(name, ".bss.rel.ro") || !strcmp(name, ".ctors") ||
                  !strcmp(name, ".dtors") || !strcmp(name, ".jcr") ||
                  !strcmp(name, ".eh_frame") ||
                  (ctx->dyn.dynexe && !strcmp(name, ".dynamic")));
    if (!relro)
        r |= ld::LD_ORPHAN_RANK_NOT_RELRO;
    if (!(flags & ld::SHF_TLS))
        r |= ld::LD_ORPHAN_RANK_NOT_TLS;
    if (type == ld::SHT_NOBITS)
        r |= ld::LD_ORPHAN_RANK_BSS;
    return r;
}

/* orphans sort by rank; .eh_frame_hdr and .eh_frame are lld synthetics, after
 * the input orphans of their rank, the header first */
VPRIV uint64_t orphan_section_key(ld::Context *ctx, const ld::InputSection *is)
{
    unsigned r = static_cast<unsigned>(ld::orphan_section_rank(
        ctx, is->flags, is->type,
        ctx->dyn.deflayout ? ld::default_output_section_name(is->name)
                           : is->name));
    unsigned syn;
    if (ld::dynamic_synthetic(ctx, is)) {
        syn = 0;
    } else if (!strcmp(is->name, ".eh_frame_hdr")) {
        syn = 2;
    } else if (!strcmp(is->name, ".eh_frame")) {
        syn = 3;
    } else {
        syn = 1;
    }

    return static_cast<uint64_t>(r) << 2 | syn;
}

VPRIV int rank_proximity(int a, int b)
{
    if (a == b) {
        return 32;
    } else {
        return std::countl_zero(
            static_cast<unsigned>(static_cast<unsigned>(a ^ b)));
    }
}

/* the rank of a script output section, from its first input section */
VPRIV int output_section_rank(ld::Context *ctx, uint32_t oi)
{
    ld::OutputSection *os = &ctx->script.sections.v[oi];
    for (const auto &command : os->commands)
        if (command.kind == ld::LD_COMMAND_INPUT_SECTION_DESCRIPTION &&
            ctx->script.input_descriptions.v[command.index].sections.n) {
            ld::InputSection *is =
                &ctx->inputs.sections
                     .v[ctx->script.input_descriptions.v[command.index]
                            .sections.v[0]];
            return ld::orphan_section_rank(
                ctx, is->flags, is->type,
                ctx->dyn.deflayout ? ld::default_output_section_name(is->name)
                                   : is->name);
        }
    return -1;
}

VPRIV void name_cache_init(ld::Context *ctx)
{
    if (ctx->layout.name_cache)
        return;
    uint32_t ncap = 1024;
    while (ncap < ctx->inputs.sections.n / 4)
        ncap *= 2;
    ctx->layout.name_cache = static_cast<ld::NameCacheEntry *>(
        ld::region_alloc(ncap * sizeof *ctx->layout.name_cache));
    memset(ctx->layout.name_cache, 0, ncap * sizeof *ctx->layout.name_cache);
    ctx->layout.name_cache_mask = ncap - 1;
    ctx->layout.name_cache_count = 0;
}

/* __start_NAME / __stop_NAME with NAME a C identifier: the NAME, else NULL */
VPRIV const char *start_stop_section_name(const char *n)
{
    const char *s;
    if (!strncmp(n, "__start_", 8)) {
        s = n + 8;
    } else if (!strncmp(n, "__stop_", 7)) {
        s = n + 7;
    } else {
        s = nullptr;
    }

    if (!s || !*s || isdigit(static_cast<unsigned char>(*s)))
        return nullptr;
    for (const char *p = s; *p; p++)
        if (!isalnum(static_cast<unsigned char>(*p)) && *p != '_')
            return nullptr;
    return s;
}

VPRIV const char *default_output_section_name(const char *n)
{
    static const char *const pfx[] = {
        ".data.rel.ro", ".data",       ".rodata",
        ".bss.rel.ro",  ".bss",        ".ldata",
        ".lrodata",     ".lbss",       ".gcc_except_table",
        ".init_array",  ".fini_array", ".tbss",
        ".tdata",       ".ctors",      ".dtors",
        ".sdata",       ".sbss",       ".text"};
    for (auto entry : pfx) {
        size_t l = strlen(entry);
        if (!strncmp(n, entry, l) && (n[l] == 0 || n[l] == '.'))
            return entry;
    }
    return n;
}
VPRIV bool dynamic_synthetic(ld::Context *ctx, const ld::InputSection *is)
{
    if (!ctx->dyn.dynexe)
        return false;
    switch (is->kind) {
    case ld::LD_SECTION_KIND_INTERPRETER:
    case ld::LD_SECTION_KIND_DYNAMIC_SYMBOLS:
    case ld::LD_SECTION_KIND_DYNAMIC_STRINGS:
    case ld::LD_SECTION_KIND_HASH_TABLE:
    case ld::LD_SECTION_KIND_GNU_HASH_TABLE:
    case ld::LD_SECTION_KIND_SYMBOL_VERSIONS:
    case ld::LD_SECTION_KIND_VERSION_REQUIREMENTS:
    case ld::LD_SECTION_KIND_DYNAMIC_RELOCATIONS:
    case ld::LD_SECTION_KIND_PLT_RELOCATIONS:
        return true;
    }
    return false;
}

} // namespace ld
