#ifndef VCC_PP_HEADER_CACHE_INTERNAL_H
#define VCC_PP_HEADER_CACHE_INTERNAL_H
/* the header cache's types: shared by the header-cache-*.c files, included by pp-internal.h (struct pp holds some of them) */
/* ---------------- header cache: types ---------------- */

/*
 * The header cache (step 2.4; -E text only for now).  Every #include is a
 * region.  While a region runs for the first time its inputs are recorded
 * exactly:
 *
 *   - every macro table entry it reads before writing it: the value at
 *     region entry, or only whether it was defined (#ifdef, defined(),
 *     include guards).  Definitions are shared pointers (see pmacro), so
 *     "same definition" is pointer equality;
 *   - #pragma once membership of the files it would enter;
 *   - names pasted from __COUNTER__ that it looks up (must be undefined);
 *
 * and its effects: the final value of every macro it wrote, the files it
 * marked once, the files it entered (dependencies, locations), the counter
 * delta, and its output text.  Uses of __COUNTER__ are relative: digit runs
 * are tracked through paste and stringify (ptok.ctr) and rewritten on
 * replay.  A region's text is a rope: its own text with the entries of the
 * nested regions it contains spliced in, so each header's text is stored
 * once however deep it is included.
 *
 * Regions nest; recording keeps one level per open region.  A read is
 * recorded in the innermost level; a level's records are merged into its
 * parent when it ends (and a replayed entry's into the level it is
 * replayed in).  A later TU with the same search path signature reaching
 * the same #include (file, search dir, spelling, nesting level, system
 * header or not) replays an entry whose inputs all match the current state
 * instead of running the header.  Regions that print diagnostics, change
 * #line state, use push/pop_macro, __DATE__/__TIME__/__TIMESTAMP__/
 * __BASE_FILE__ or __COUNTER__ in a directive are not cached.  Entries are
 * immutable and shared by all threads.
 */
#define PP_HEADER_CACHE_DEFINED                                                \
    (pp::MacroEntry::                                                          \
         defined_only()) /* read: only "defined" was read, and it was */
inline constexpr auto PP_HEADER_CACHE_NONE = 0xffffffffu;
inline constexpr auto PP_HEADER_CACHE_LEVEL_MAX = 64;

namespace pp
{

struct HeaderCacheRead {
    uint32_t id = 0, _pad = 0;
    pp::MacroEntry
        value; /* value at entry (enabled), or PP_HEADER_CACHE_DEFINED */
};

struct HeaderCacheOnceMark {
    const lex::File *f;
    uint32_t was_present;
};

struct HeaderCacheFile {
    const lex::File *f;
    const pp::Skeleton *fi;
    const char *name, *spath;
    uint32_t namelen, record_base;
    uint8_t sys, guard_open;
};

/* __COUNTER__ digits: in a token's spelling (cprov) or in an entry's own text (hctr) */
struct HeaderCacheCounterProvenance {
    uint32_t value;
    uint32_t offset;
    uint16_t length,
        next_run; /* next run in the same token (a chain, increasing off) */
};

struct HeaderCacheCounterRun {
    uint32_t off, len, relative; /* own-text offset; value - counter at entry */
}; /* tokens: off = own-token index, len = byte offset << 16 | length */

/* a lookup of an identifier pasted from __COUNTER__ (it was undefined) */
struct HeaderCacheCounterNameRead {
    const char *s;
    uint32_t len, off, digit_length, relative;
};

struct HeaderCacheEntry;

struct HeaderCacheChild {
    const pp::HeaderCacheEntry *e;
    const uint32_t *exclusions;
    uint32_t exclusion_count;
};

/*
 * A stored token (12 bytes; ptok is 24).  LEX_TOKEN_IDENTIFIER: sp is the id and the
 * spelling the id's.  Others: sp - 1 is the spelling's offset / 16 in the
 * shared region (pp_header_cache_blob_get: stored once).  PP_HEADER_CACHE_TOKEN_ESCAPE: sp indexes the entry's
 * escapes (full ptoks: spliced identifiers, long spellings, odd ids).
 */
struct HeaderCacheToken {
    uint32_t spelling;
    uint32_t loc; /* offset from the base + 1, 0: none */
    uint8_t kind, flags;
    uint16_t len;
};
inline constexpr auto PP_HEADER_CACHE_TOKEN_ESCAPE = 128;

static inline void header_cache_token_load(pp::Ptok *t,
                                           const pp::HeaderCacheToken *h,
                                           const pp::Ptok *xtk,
                                           const char *sbase, uint32_t base)
{
    if (h->flags & PP_HEADER_CACHE_TOKEN_ESCAPE) [[unlikely]] {
        *t = xtk[h->spelling];
    } else {
        t->kind = h->kind;
        t->flags = h->flags;
        t->len = h->len;
        t->ctr = 0;
        if (h->kind == lex::LexTokenIdentifier) {
            t->id = h->spelling;
            t->s = common::intern_ents[h->spelling].s;
        } else {
            t->id = 0;
            t->s = sbase + (static_cast<size_t>(h->spelling - 1) << 4);
        }
    }
    if (h->loc) {
        t->loc = base + h->loc - 1;
    } else {
        t->loc = 0;
    }
}

struct HeaderCacheSegment {
    uint32_t
        at; /* own-text offset (tokens: own-token index) the child goes before */
    uint32_t counter_delta; /* child's counter at entry - ours */
    const pp::HeaderCacheEntry *child;
    uint32_t location_base_delta; /* tokens: child's location base - ours */
};

/*
 * Arrays of reads and writes are stored as chunks deduplicated across all
 * entries (an enclosing header's arrays repeat its children's runs).  The
 * cuts are content defined (by id), so the same run of ids cuts the same
 * way wherever it occurs.
 */
struct HeaderCacheChunk {
    _Alignas(16) uint64_t h;
    uint32_t n,
        element_size; /* elements, element size (1: a blob of n bytes) */
};

static inline const char *header_chunk_data(const pp::HeaderCacheChunk *p)
{
    return reinterpret_cast<const char *>(p + 1);
}

struct HeaderCacheVector {
    const pp::HeaderCacheChunk *const *chunks;
    uint32_t chunk_count, n; /* chunks, elements */
};

/* for (const T *x ...) over the elements of v; break leaves only the inner loop */
#define PP_HEADER_CACHE_VECTOR_FOR(v, T, x)                                    \
    for (uint32_t hvi_ = 0; hvi_ < (v).chunk_count; hvi_++)                    \
        for (const T *x = (const T *)(const void *)pp::header_chunk_data(      \
                         (v).chunks[hvi_]),                                    \
                     *x##_e = x + (v).chunks[hvi_]->n;                         \
             x < x##_e; x++)

/*
 * An include lookup an entry made itself that depended on the search
 * directories (used > 0).  The entry's ndirs/psig say the directories it
 * depended on were the same; where they differ, the entry still holds when
 * each such lookup gives the same answer here (pp_header_cache_lookups_match): PostgreSQL
 * puts a per-target directory first, which every lookup passes through.
 */
struct HeaderCacheLookup {
    const char *name; /* as written */
    const char *from; /* the includer's spath (NULL: no includer) */
    const char *path; /* the answer's spelling (NULL: not found) */
    const lex::File *f;
    int32_t from_search_directory, search_directory;
    uint32_t name_length, from_directory_length;
    uint8_t angled, next, from_builtin, is_system;
};

struct HeaderCacheEntry {
    pp::HeaderCacheEntry *next_variant;
    pp::HeaderCacheVector
        guard_reads; /* inputs: include guards (v: PP_HEADER_CACHE_DEFINED or 0); checked first */
    pp::HeaderCacheVector
        undefined_reads; /* inputs: ids read while undefined (uint32_t) */
    pp::HeaderCacheVector value_reads; /* inputs: other reads */
    pp::HeaderCacheVector writes;      /* delta: (id, new value) */
    const pp::HeaderCacheOnceMark *once_marks;
    const lex::File *const *once_additions;
    const pp::HeaderCacheFile *files;
    const char *own_text;                   /* own text */
    const pp::HeaderCacheToken *own_tokens; /* token entries: own tokens */
    const pp::Ptok
        *escape_tokens; /* their escapes (PP_HEADER_CACHE_TOKEN_ESCAPE) */
    const pp::HeaderCacheCounterRun *counter_runs;
    const pp::HeaderCacheCounterNameRead *counter_name_reads;
    const pp::HeaderCacheSegment *segments;
    /*
	 * Child entries in order: their reads are this entry's inputs except
	 * the ids this entry wrote before the child (ex, sorted), and their
	 * deltas apply before this entry's own (dl: the ids whose last write was
	 * this entry's own).  Reads and writes are stored once, in the entry
	 * that made them.
	 */
    const struct pp::HeaderCacheChild *children;
    uint32_t child_count;
    const pp::HeaderCacheLookup
        *lookups; /* its own lookups that depended on the search directories */
    uint32_t lookup_count;
    size_t own_length, total_length; /* own text (tokens); with the children */
    int32_t
        include_level; /* __INCLUDE_LEVEL__ used: the include depth it ran at (-1: not used) */
    uint32_t search_directory_count,
        search_path_signature; /* leading search directories its lookups depended on; their id */
    const uint32_t *
        brace_pairs; /* token entries: outermost '{' '}' pairs of the own tokens with no child
				   inside, (open, close) own-token indices, by open (pp_lazy_body_skip) */
    uint32_t brace_pair_count;
    uint32_t once_mark_count, once_addition_count, file_count,
        counter_run_count, counter_name_read_count, segment_count, token_span,
        counter_delta;
    uint8_t has_content, first_at_line_start, end_column, owed_spacing_at_end;
    uint8_t directive_on_line_at_end;
    uint8_t previous_kind, previous_is_wide_prefix,
        previous_after_period; /* the printer's last token at the end (pp.pk...) */
};

struct HeaderCacheKey {
    uint64_t hash;
    const lex::File *f;
    const char *spath;
    uint32_t signature, file_depth;
    int32_t search_directory;
    uint8_t is_system;
    std::atomic<pp::HeaderCacheEntry *> head;
    std::atomic<uint32_t> variant_count;
};

/* recording, per TU */
enum {
    PpHeaderCacheTouchRead = 1,
    PpHeaderCacheTouchWrite = 2,
    PpHeaderCacheTouchGuard = 4 /* the read was an include guard check */,
    PpHeaderCacheTouchOwn =
        8 /* the last write was the level's own (not a child entry's) */
};

struct HeaderCacheTouchRecord { /* a level's first touch of an id */
    uint32_t id = 0, flags = 0; /* HT_* */
    pp::MacroEntry
        v; /* PP_HEADER_CACHE_TOUCH_READ: value at entry or PP_HEADER_CACHE_DEFINED */
    uint64_t previous_stamp =
        0; /* the id's stamp before (the enclosing levels') */
};

struct HeaderCacheCounterPosition { /* __COUNTER__ digits in the output */
    size_t position;
    uint32_t len, val;
};

struct HeaderCacheCounterRead { /* hcread while recording: absolute value */
    const char *s;
    uint32_t len, off, dlen, val;
};

struct
    HeaderCacheRecordedSegment { /* a child entry's text (tokens) in the output */
    size_t start, end;
    const pp::HeaderCacheEntry *child;
    uint32_t counter_at_start;
    uint32_t location_base_at_start; /* tokens: its location base */
};

struct HeaderCacheLevel {
    pp::HeaderCacheKey *key;
    uint32_t serial;
    int depth, errors_at_start, warnings_at_start, text_started;
    uint32_t touches_at_start, once_marks_at_start, counter_positions_at_start,
        counter_reads_at_start,
        segments_at_start; /* starts in the stacks below */
    uint32_t files_at_start, location_base_at_start, once_files_at_start,
        line_marks_at_start, pushed_macros_at_start;
    unsigned counter_at_start;
    size_t text_at_start;
    uint8_t first_sol, uses_level;
    uint32_t nfile, ndirs;
    uint32_t children_at_start,
        child_exclusions_at_start; /* starts in rec.children, rec.child_exclusions */
    uint32_t lookups_at_start; /* start in rec.lookups */
};

struct HeaderCacheRecordedChild { /* a child entry of a level while recording */
    const pp::HeaderCacheEntry *e;
    uint32_t exclusions_start,
        exclusion_count; /* its exclusions in rec.child_exclusions */
};

inline constexpr auto PP_HEADER_CACHE_TOUCH_MAX = 1u << 24;

inline constexpr auto PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX = 65535u;

inline constexpr auto PP_HEADER_CACHE_COUNTER_READ_MAX = 65536u;

/* ---------------- header cache: shared table ---------------- */

struct HeaderCacheStatisticsCounters {
    std::atomic<unsigned long> hit, miss, rec, uncacheable, full,
        bytes_replayed, bytes_rec, mem;
    std::atomic<unsigned long> nru, nrv, ndl, nfe, nvalid, nchecked;
    std::atomic<unsigned long> b_rd, b_dl, b_once, b_fe, b_text, b_seg,
        b_ent; /* bytes stored, by kind */
};

/* ---------------- header cache: regions ---------------- */

inline constexpr auto PP_HEADER_CACHE_VARIANT_MAX = 64; /* entries per key */
inline constexpr auto PP_HEADER_CACHE_ONCE_MARK_MAX = 1u << 20;
inline constexpr auto PP_HEADER_CACHE_SEGMENT_MAX = 1u << 20;

inline constexpr auto PP_HEADER_CACHE_TOKEN_MAX = 1u << 24;
#define PP_HEADER_CACHE_SPELLING_BYTES_MAX ((size_t)1 << 28)
inline constexpr auto PP_HEADER_CACHE_CHILD_MAX = 1u << 20;
inline constexpr auto PP_HEADER_CACHE_CHILD_EXCLUSION_MAX = 1u << 22;
inline constexpr auto PP_HEADER_CACHE_LOOKUP_MAX = 1u << 16;

struct RecordingSpareBufferSet {
    pp::HeaderCacheTouchRecord *t;
    pp::HeaderCacheOnceMark *ord;
    pp::HeaderCacheCounterPosition *ctr;
    pp::HeaderCacheCounterRead *crd;
    pp::HeaderCacheRecordedSegment *seg;
    pp::HeaderCacheRecordedChild *kid;
    uint32_t *kex;
    pp::HeaderCacheLookup *lk;
    pp::HeaderCacheCounterProvenance *cp;
};

} // namespace pp
#endif
