/* vcc preprocessor: header cache: may an #include be a region, and does an entry's recorded input match this TU */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* can an #include here be a region? */
bool header_cache_region_is_allowed(const pp::Context *p)
{
    /* (a header replayed from the cache would not say which macros it used) */
    return p->header_cache_on && p->unused_macros.empty() &&
           p->options_signature != PP_HEADER_CACHE_NONE &&
           p->recording.level_count < PP_HEADER_CACHE_LEVEL_MAX &&
           p->context_depth == p->file_context_count &&
           !p->scratch_token_count && !p->owed_spacing &&
           !p->argument_preexpansion && !p->collecting_arguments &&
           !p->in_directive;
}

/* exclusions along a path of child entries: reads of these ids are not inputs */
struct HeaderCacheExclusionSet {
    const uint32_t *ex;
    uint32_t n;
};

static bool
header_cache_exclusion_set_has(const pp::HeaderCacheExclusionSet *xs,
                               int lex_character_next, uint32_t id)
{
    for (int f = 0; f < lex_character_next; f++) {
        uint32_t lo = 0, hi = xs[f].n;

        while (lo < hi) {
            uint32_t m = (lo + hi) / 2;

            if (xs[f].ex[m] < id)
                lo = m + 1;
            else
                hi = m;
        }
        if (lo < xs[f].n && xs[f].ex[lo] == id)
            return true;
    }
    return false;
}

/* the search directories e depended on (with its children) are not this TU's: its own lookups must give the same answers */
static inline bool
header_cache_search_directories_differ(const pp::Context *p,
                                       const pp::HeaderCacheEntry *e)
{
    return static_cast<int>(e->search_directory_count) > p->options->ndirs ||
           p->search_path_signatures[e->search_directory_count] !=
               e->search_path_signature;
}

/* e's own reads (guards first) hold in this state, except excluded ids */
static bool header_cache_own_reads_valid(pp::Context *p,
                                         const pp::HeaderCacheEntry *e,
                                         const pp::HeaderCacheExclusionSet *xs,
                                         int lex_character_next)
{
    for (const pp::HeaderCacheRead *r :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->guard_reads))
        if (static_cast<bool>(pp::macro_table_get(p, r->id)) !=
                static_cast<bool>(r->value) &&
            !(lex_character_next && pp::header_cache_exclusion_set_has(
                                        xs, lex_character_next, r->id)))
            return false;
    for (const uint32_t *r :
         pp::header_cache_elements<uint32_t>(e->undefined_reads))
        if (pp::macro_table_get(p, *r) &&
            !(lex_character_next &&
              pp::header_cache_exclusion_set_has(xs, lex_character_next, *r)))
            return false;
    for (const pp::HeaderCacheRead *r :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->value_reads)) {
        pp::MacroEntry c = pp::macro_table_get(p, r->id).enabled(),
                       v = r->value;

        if ((v == pp::MacroEntry::defined_only() ? !c : c != v) &&
            !(lex_character_next && pp::header_cache_exclusion_set_has(
                                        xs, lex_character_next, r->id)))
            return false;
    }
    return !e->lookup_count ||
           !pp::header_cache_search_directories_differ(p, e) ||
           pp::header_cache_lookups_match(p, e);
}

static bool header_cache_tree_valid(pp::Context *p,
                                    const pp::HeaderCacheEntry *e,
                                    pp::HeaderCacheExclusionSet *xs,
                                    int lex_character_next);

/* e's child entries' reads hold (a verdict without exclusions is memoised per pp_header_cache_entry_serve) */
static bool header_cache_children_valid(pp::Context *p,
                                        const pp::HeaderCacheEntry *e,
                                        pp::HeaderCacheExclusionSet *xs,
                                        int lex_character_next)
{
    for (uint32_t i = 0; i < e->child_count; i++) {
        const pp::HeaderCacheChild *k = &e->children[i];
        bool ok = false;

        if (!lex_character_next && !k->exclusion_count) {
            uint32_t h =
                common::hash_u64(std::bit_cast<uintptr_t>(k->e) >> 4) >> 20;

            if (p->child_verdicts[h].e == k->e &&
                p->child_verdicts[h].gen == p->child_verdict_generation) {
                ok = p->child_verdicts[h].ok;
            } else {
                ok = pp::header_cache_tree_valid(p, k->e, xs, 0);
                p->child_verdicts[h].e = k->e,
                p->child_verdicts[h].gen = p->child_verdict_generation,
                p->child_verdicts[h].ok = ok;
            }
        } else {
            int m = lex_character_next;

            if (k->exclusion_count &&
                lex_character_next < PP_HEADER_CACHE_LEVEL_MAX)
                xs[m++] = VCC_LITERAL(pp::HeaderCacheExclusionSet,
                                      k->exclusions, k->exclusion_count);
            ok = pp::header_cache_tree_valid(p, k->e, xs, m);
        }
        if (!ok)
            return false;
    }
    return true;
}

static bool header_cache_tree_valid(pp::Context *p,
                                    const pp::HeaderCacheEntry *e,
                                    pp::HeaderCacheExclusionSet *xs,
                                    int lex_character_next)
{
    return pp::header_cache_own_reads_valid(p, e, xs, lex_character_next) &&
           pp::header_cache_children_valid(p, e, xs, lex_character_next);
}

bool header_cache_entry_is_valid(pp::Context *p, const pp::HeaderCacheEntry *e)
{
    std::array<pp::HeaderCacheExclusionSet, PP_HEADER_CACHE_LEVEL_MAX + 1> xs;

    if (e->include_level >= 0 && e->include_level != p->file_context_count)
        return false;
    for (const pp::HeaderCacheRead *r :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->guard_reads))
        if (static_cast<bool>(pp::macro_table_get(p, r->id)) !=
            static_cast<bool>(r->value))
            return false;
    for (uint32_t i = 0; i < e->once_mark_count; i++)
        if ((pp::once_file_find(p, e->once_marks[i].f) >= 0) !=
            static_cast<bool>(e->once_marks[i].was_present))
            return false;
    for (const uint32_t *r :
         pp::header_cache_elements<uint32_t>(e->undefined_reads))
        if (pp::macro_table_get(p, *r))
            return false;
    for (const pp::HeaderCacheRead *r :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->value_reads)) {
        pp::MacroEntry c = pp::macro_table_get(p, r->id).enabled(),
                       v = r->value;

        if (v == pp::MacroEntry::defined_only() ? !c : c != v)
            return false;
    }
    if (e->lookup_count && pp::header_cache_search_directories_differ(p, e) &&
        !pp::header_cache_lookups_match(p, e))
        return false;
    if (!pp::header_cache_children_valid(p, e, xs.data(), 0))
        return false; /* (before the costly counter-name lookups) */
    for (uint32_t i = 0; i < e->counter_name_read_count; i++) {
        const pp::HeaderCacheCounterNameRead *r = &e->counter_name_reads[i];
        std::array<char, 4096 + 40> b;
        int dl = pp::unsigned_format(b.data() + r->off,
                                     p->counter_value + r->relative);
        size_t n = r->off + static_cast<size_t>(dl) +
                   (r->len - r->off - r->digit_length);
        uint32_t id = 0;

        memcpy(b.data(), r->s, r->off);
        memcpy(b.data() + r->off + dl, r->s + r->off + r->digit_length,
               r->len - r->off - r->digit_length);
        memset(b.data() + n, 0, 16);
        id = port::intern_find(b.data(), n, port::intern_hash(b.data(), n));
        if (id && pp::macro_table_get(p, id))
            return false;
    }
    return true;
}

} // namespace pp

} // extern "C++"
