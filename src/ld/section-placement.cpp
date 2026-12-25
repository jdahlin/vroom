/* The header size, the input-section-name cache, committing sections to output sections, and lld's orphan section ranking. */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <bit>

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- layout ---------------- */

VPRIV uint64_t headers_size(ld::Context *ctx)
{
    uint64_t selected = 0;
    if (ctx->script.has_phdrs) {
        selected = ctx->script.segments.n;
    } else if (ctx->dyn.deflayout) {
        selected = ctx->dyn.def_nph;
    } else {
        selected = ctx->layout.program_headers.n;
    }
    return sizeof(ld::ElfFileHeader) + selected * sizeof(ld::ElfProgramHeader);
}

/* ---------------- section assignment ---------------- */

/* the input-section-name cache (ld_layout.name_cache): grown at half full, an
   -ffunction-sections link has about as many names as sections */
static void name_cache_grow(ld::Context *ctx)
{
    uint32_t ncap = (ctx->layout.name_cache_mask + 1) * 2;
    auto *nc = static_cast<ld::NameCacheEntry *>(
        ld::region_alloc(ncap * sizeof(ld::NameCacheEntry)));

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
        if (c->kind != ld::LdCommandOutputSection)
            continue;
        ld::OutputSection *os = &ctx->script.sections.v[c->index];
        for (uint32_t k = 0; k < os->commands.n && res == LD_NONE; k++) {
            ld::Command *cc = &os->commands.v[k];
            if (cc->kind != ld::LdCommandInputSectionDescription)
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

/* whether x sorts before y: by name (when sorting by name), key, then
   section */
static bool section_sort_entry_before(const ld::SectionSortEntry &x,
                                      const ld::SectionSortEntry &y)
{
    if (x.name || y.name) {
        int c = strcmp(x.name, y.name);
        if (c)
            return c < 0;
    }
    if (x.key != y.key)
        return x.key < y.key;
    return x.section < y.section;
}

VPRIV void section_ids_sort(ld::Context *ctx, uint32_t *ids, uint32_t n,
                            int order)
{
    if (n < 2)
        return;
    auto *t = static_cast<ld::SectionSortEntry *>(ld::region_alloc(
        static_cast<uint64_t>(n) * sizeof(ld::SectionSortEntry)));
    for (uint32_t i = 0; i < n; i++) {
        const ld::InputSection *is = &ctx->inputs.sections.v[ids[i]];
        t[i] = VCC_LITERAL(ld::SectionSortEntry, .section = ids[i]);
        if (order == ld::LdSectionOrderName)
            t[i].name = is->name;
        else if (order == ld::LdSectionOrderAlignmentDescending)
            t[i].key = UINT32_MAX - is->alignment;
        else
            t[i].key = ld::input_section_address(ctx, ids[i], 0);
    }
    std::sort(t, t + n, ld::section_sort_entry_before);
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
                os->type = ld::ShtProgbits;
            } else {
                os->type = is->type;
            }
        } else if (os->type != ld::ShtNobits || is->type != ld::ShtNobits)
            os->type = ld::ShtProgbits;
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
        os->flags &= ~static_cast<uint64_t>(ld::ShfAlloc);
    common::keep_max(os->address_alignment, is->alignment);
}

/* lld's getSectionRank bits that order allocated sections: read-only, code,
 * then writable with RELRO (TLS first) before the rest and bss last; -1 for
 * non-allocated.  Orphans go next to the section whose rank shares the most
 * leading bits (lld getRankProximity) */
enum {
    LdOrphanRankWrite = 1 << 14,
    LdOrphanRankExecuteWrite = 1 << 13,
    LdOrphanRankExecute = 1 << 12,
    LdOrphanRankReadOnlyData = 1 << 11,
    LdOrphanRankNotRelro = 1 << 9,
    LdOrphanRankNotTls = 1 << 8,
    LdOrphanRankBss = 1 << 7
};
/* lld isRelroSection's names (an array's too: of mixed types, it is PROGBITS) */
VPRIV bool section_name_is_relro(const char *name)
{
    return !strcmp(name, ".data.rel.ro") || !strcmp(name, ".bss.rel.ro") ||
           !strcmp(name, ".ctors") || !strcmp(name, ".dtors") ||
           !strcmp(name, ".jcr") || !strcmp(name, ".eh_frame") ||
           !strcmp(name, ".fini_array") || !strcmp(name, ".init_array") ||
           !strcmp(name, ".preinit_array");
}

VPRIV int orphan_section_rank(ld::Context *ctx, uint64_t flags, uint32_t type,
                              const char *name)
{
    int r = 0;

    if (!(flags & ld::ShfAlloc))
        return -1;
    if ((flags & ld::ShfExecinstr)) {
        r = ld::LdOrphanRankExecute;
        if (flags & ld::ShfWrite)
            r = ld::LdOrphanRankExecuteWrite;
    } else if ((flags & ld::ShfWrite)) {
        r = ld::LdOrphanRankWrite;
    } else {
        r = ld::LdOrphanRankReadOnlyData;
    }
    bool relro = (flags & ld::ShfWrite) &&
                 ((flags & ld::ShfTls) || type == ld::ShtInitArray ||
                  type == ld::ShtFiniArray || type == ld::ShtPreinitArray ||
                  !strcmp(name, ".got") || ld::section_name_is_relro(name) ||
                  (ctx->dyn.dynexe && !strcmp(name, ".dynamic")));
    /* (executable ones come before the RELRO run, not in it: those that are
       RELRO by name are the last of them, for one PT_GNU_RELRO) */
    if (relro == ((flags & ld::ShfExecinstr) != 0))
        r |= ld::LdOrphanRankNotRelro;
    if (!(flags & ld::ShfTls))
        r |= ld::LdOrphanRankNotTls;
    if (type == ld::ShtNobits)
        r |= ld::LdOrphanRankBss;
    return r;
}

/* orphans sort by rank; .eh_frame_hdr and .eh_frame are lld synthetics, after
 * the input orphans of their rank, the header first (flags, type: those of the
 * output section) */
VPRIV uint64_t orphan_section_key(ld::Context *ctx, const ld::InputSection *is,
                                  uint64_t flags, uint32_t type)
{
    auto r = static_cast<unsigned>(ld::orphan_section_rank(
        ctx, flags, type,
        ctx->dyn.deflayout ? ld::default_output_section_name(is->name)
                           : is->name));
    unsigned syn = 0;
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
    }
    return std::countl_zero(static_cast<unsigned>(a ^ b));
}

/* the rank of an output section: that of the orphans it was made for, or from its first input section */
VPRIV int output_section_rank(ld::Context *ctx, uint32_t oi)
{
    ld::OutputSection *os = &ctx->script.sections.v[oi];
    for (const auto &command : os->commands)
        if (command.kind == ld::LdCommandInputSectionDescription &&
            ctx->script.input_descriptions.v[command.index].sections.n) {
            if (os->orphan_rank)
                return os->orphan_rank;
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
    const char *s = nullptr;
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
    static const auto pfx = std::to_array<const char *const>(
        {".data.rel.ro", ".data", ".rodata", ".bss.rel.ro", ".bss", ".ldata",
         ".lrodata", ".lbss", ".gcc_except_table", ".init_array", ".fini_array",
         ".tbss", ".tdata", ".ctors", ".dtors", ".sdata", ".sbss", ".text"});
    for (const auto *entry : pfx) {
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
    case ld::LdSectionKindInterpreter:
    case ld::LdSectionKindDynamicSymbols:
    case ld::LdSectionKindDynamicStrings:
    case ld::LdSectionKindHashTable:
    case ld::LdSectionKindGnuHashTable:
    case ld::LdSectionKindSymbolVersions:
    case ld::LdSectionKindVersionRequirements:
    case ld::LdSectionKindDynamicRelocations:
    case ld::LdSectionKindPltRelocations:
        return true;
    }
    return false;
}

} // namespace ld
