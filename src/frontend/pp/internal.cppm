module;

// (the standard library headers that the ones below include: [using.headers]/3)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <errno.h>
#include <initializer_list>
#include <limits.h>
#include <limits>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <time.h>
#include <type_traits>
#include <utility>

module pp:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "common/attributes.h"
#include "common/indexed-table.h"
#include "common/literal.h"
#include "port/stack-guard.h"
#include "frontend/pp/dircache.h"
#include "port/intern.h"
#include "common/fail.h"
#include "frontend/lex/keywords.h"
#include "port/job-regions.h"
#include "common/region.h"
#include "common/vector.h"
#include "arch/x64/x86features.h"
#include "diag/diag.h"
#include "frontend/lex/lex.h"
#include "port/cpu.h"
#include "port/fd.h"
#include "common/format.h"
#include "port/path.h"
#include "port/sync.h"
#include "port/file.h"
#include "port/memory.h"
#include "common/hash.h"
#include "common/hash-table.h"
#include "port/crc32c.h"
#include "common/buffer.h"
#include "port/reserve.h"
#include "frontend/pp/pp.h"
#include "frontend/pp/cxx.h"

namespace pp
{

/* ---------------- per-file skeleton ---------------- */

enum {
    PpDirectiveOther,
    PpDirectiveNull,
    PpDirectiveIf,
    PpDirectiveIfdef,
    PpDirectiveIfndef,
    PpDirectiveElif,
    PpDirectiveElifdef,
    PpDirectiveElifndef,
    PpDirectiveElse,
    PpDirectiveEndif,
    PpDirectiveDefine,
    PpDirectiveUndef,
    PpDirectiveInclude,
    PpDirectiveIncludeNext,
    PpDirectiveImport,
    PpDirectivePragma,
    PpDirectiveError,
    PpDirectiveWarning,
    PpDirectiveLine,
    PpDirectiveLineMarker,
    PpDirectiveIdent,
    PpDirectiveImacros,
    PpDirectiveEmbed,
};

struct DirectiveSpan {
    uint32_t hash_token; /* the '#' */
    uint32_t end_token;  /* first token after the line */
    uint32_t
        next_in_group; /* conditionals: next #elif/#else/#endif of the group */
    uint32_t kind;
};

struct Macro;
struct IncludeAnswer;

struct Skeleton {
    const pp::DirectiveSpan *directives;
    std::atomic<const pp::Macro *>
        *macros; /* per directive: the #define's macro, built once */
    std::atomic<const pp::IncludeAnswer *> *
        include_answers; /* per directive: #include "x" / <x>, its last answer */
    uint32_t directive_count;
    uint32_t guard_macro;      /* controlling macro id, 0 if none */
    int unbalanced;            /* unbalanced conditionals */
    uint32_t unbalanced_token; /* ... the directive name's token */
    uint32_t
        *line_offsets; /* offsets of '\n', built on first __LINE__ (atomic) */
    uint32_t line_count;
};

/* ---------------- arenas ---------------- */

/* ---------------- macros ---------------- */

enum { PpMacroObjectLike, PpMacroFunctionLike, PpMacroBuiltin };
enum {
    PpMacroFlagVariadic = 1,
    PpMacroFlagPaste = 2,
    PpMacroFlagVaOpt = 4,
    PpMacroFlagBadHash =
        8, /* '#' not before a parameter: an error unless assembler */
    PpMacroFlagHasHash = 16, /* a '#' in the body */
    PpMacroFlagUnknownToken =
        32, /* an unknown token in the body (-Winvalid-pp-token) */
};
enum {
    PpBuiltinNone,
    PpBuiltinFile,
    PpBuiltinLine,
    PpBuiltinCounter,
    PpBuiltinDate,
    PpBuiltinTime,
    PpBuiltinTimestamp,
    PpBuiltinBaseFile,
    PpBuiltinFileName,
    PpBuiltinIncludeLevel,
    PpBuiltinFltEvalMethod,
    PpBuiltinPragma,
    PpBuiltinMicrosoftPragma,
    PpBuiltinHasAttribute,
    PpBuiltinHasBuiltin,
    PpBuiltinHasFeature,
    PpBuiltinHasExtension,
    PpBuiltinHasCAttribute,
    PpBuiltinHasCppAttribute,
    PpBuiltinHasDeclspecAttribute,
    PpBuiltinHasWarning,
    PpBuiltinHasConstexprBuiltin,
    PpBuiltinIsTargetArchitecture,
    PpBuiltinIsTargetOs,
    PpBuiltinIsTargetVendor,
    PpBuiltinIsTargetEnvironment,
    PpBuiltinIsTargetVariantOs,
    PpBuiltinIsTargetVariantEnvironment,
    PpBuiltinBuildingModule,
    PpBuiltinIsIdentifier,
    PpBuiltinHasInclude,
    PpBuiltinHasIncludeNext,
    PpBuiltinHasEmbed,
};

/*
 * Macro definitions are immutable and shared by all TUs, so that "the same
 * definition" is one pointer (the header cache compares macro table entries
 * by pointer): a #define in a header is built once per directive site
 * (pfile.macros), one in the main file or <built-in> is made canonical by its
 * content (pp_macro_canonical_get), and the builtin macros are process-wide.
 */
struct Macro {
    const lex::Token *body;
    const lex::Token *
        parameter_list; /* function-like: "(" ... ")" (plist[0, nplist)), for -dM */
    const char *source;
    const uint32_t
        *parameter_indices; /* per body token: parameter index + 1, or 0 */
    uint32_t body_count, name;
    uint32_t hash; /* pp_macro_canonical_get */
    uint32_t parameter_count, parameter_list_count;
    uint8_t kind, flags, builtin;
};

inline constexpr auto PP_MACRO_PAGE_BITS = 11;
inline constexpr auto PP_MACRO_PAGE_SIZE = 1u << PP_MACRO_PAGE_BITS;
inline constexpr auto PP_MACRO_DIRECTORY_SIZE =
    (1u << VINTERN_ID_BITS) >> PP_MACRO_PAGE_BITS;

/* ---------------- contexts ---------------- */

enum { PpContextFile, PpContextLexed, PpContextTokens, PpContextServed };

struct PpContext {
    uint8_t type;
    uint8_t
        barrier; /* yields LEX_TOKEN_EOF when exhausted instead of popping */
    uint8_t
        first_flags; /* 0x80 | SOL/SPACE for the first token (macro contexts) */
    uint8_t
        location_per_token; /* PP_CONTEXT_LEXED: loc = loc + offset (a directive line) */
    uint8_t
        trailing_space; /* PP_CONTEXT_TOKENS: ended in an empty argument after a space: the next token gets one */
    uint32_t index, count;
    uint32_t
        location; /* PP_CONTEXT_FILE: file base; PP_CONTEXT_LEXED: expansion loc */
    uint32_t macro_to_enable; /* macro to re-enable when popped */
    const lex::Token *lexed_tokens;
    const pp::Ptok *tokens;
    const struct HeaderCacheToken *
        stored_tokens; /* PP_CONTEXT_SERVED: the entry's own tokens (pt: its escapes) */
    const char *source; /* (PP_CONTEXT_SERVED: the shared region's base) */
    /* PP_CONTEXT_FILE */
    const lex::File *lex_file;
    const pp::Skeleton *skeleton;
    uint32_t next_directive;  /* next directive */
    int32_t search_directory; /* search dir it was found in, -1 if none */
    uint32_t file_index;      /* fent index */
    const char *
        spelled_path; /* the path as clang spells it (f->path is the cache key) */
    uint32_t
        spelled_directory_length; /* length of spath's directory part, '/' included */
    /* PP_CONTEXT_SERVED: a header cache entry's tokens (pt, n), its children spliced in */
    const struct HeaderCacheEntry *entry;
    uint32_t next_segment,
        next_counter_run;  /* next segment, next __COUNTER__ record */
    unsigned counter_base; /* __COUNTER__ at the entry's start */
    uint8_t
        top_level; /* outermost: owes the entry's pend_out when done (2: a top-level region) */
    uint8_t
        unrecorded; /* replayed while recording: its token positions are reserved, not copied */
};

struct FileEntry {
    uint32_t location_base;
    const lex::File *lex_file;
    const pp::Skeleton *skeleton;
    const char *name; /* for __FILE__ (prefix map applied) */
    uint32_t name_length;
    const char *spelled_path; /* as spelled, for dependency files */
    uint8_t
        is_system; /* a system header (found in a system directory, or included by one) */
    uint8_t
        guard_open; /* its include guard's macro was undefined when it was entered: from then on
					   clang knows the guard (MultipleIncludeOpt) and does not enter it again */
    uint32_t
        included_from; /* the #include's location (0: the main file, <built-in>, or a cached replay) */
    uint32_t
        diagnostic_state; /* the #pragma diagnostic state where it was entered (diag::Engine::pragma_state) */
    const char *
        comment_position; /* -C: its comments before here are printed or dropped (NULL: none yet) */
    uint32_t
        comments_checked; /* -Winvalid-utf8: read up to here (comment-encoding.cpp) */
    uint32_t
        prefix_file; /* its index + 1 among a hidden prefix's files, 0: none */
    bool module_file; /* a module file's text (module_text_enter) */
    uint32_t last_line_mark; /* its number + 1, 0: none */
};

inline constexpr auto PP_CONTEXT_MAX = 1u << 15;
inline constexpr auto PP_SCRATCH_TOKENS_MAX = 1u << 24;

/*
 * A macro table entry: none (null), a macro, or a macro while it expands
 * (bit 0 set: disabled).  A tagged pointer kept as a pointer, not an
 * integer, so that it keeps its provenance: a pointer made from an integer
 * points to no object under Fil-C (and only by convention in C++).
 */
class MacroEntry
{
    const void *bits_ = nullptr;
    explicit MacroEntry(const void *b) : bits_(b)
    {
    }

  public:
    MacroEntry() = default;
    explicit MacroEntry(const pp::Macro *m) : bits_(m)
    {
    }
    /* the header cache's "only defined() was read, and it was" */
    static MacroEntry defined_only();
    uintptr_t bits() const
    {
        return std::bit_cast<uintptr_t>(bits_);
    }
    explicit operator bool() const
    {
        return bits_ != nullptr;
    }
    bool disabled() const
    {
        return (bits() & 1) != 0;
    }
    /* the same entry with bit 0 clear (enabled) or set (disabled) */
    MacroEntry enabled() const
    {
        return MacroEntry(static_cast<const char *>(bits_) - (bits() & 1));
    }
    MacroEntry disabled_entry() const
    {
        return MacroEntry(static_cast<const char *>(enabled().bits_) + 1);
    }
    const pp::Macro *macro() const
    {
        return static_cast<const pp::Macro *>(enabled().bits_);
    }
    bool operator==(const MacroEntry &) const = default;
};
alignas(8) inline constexpr char macro_entry_defined = 0;
inline MacroEntry MacroEntry::defined_only()
{
    return MacroEntry(&macro_entry_defined);
}

/* the header cache's types (header-cache-internal.h) */
} // namespace pp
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
inline constexpr auto PP_HEADER_CACHE_NONE = 0xffffffffu;
inline constexpr auto PP_HEADER_CACHE_LEVEL_MAX = 64;

namespace pp
{

struct HeaderCacheRead {
    uint32_t id = 0, _pad = 0;
    pp::MacroEntry
        value; /* value at entry (enabled), or pp::MacroEntry::defined_only() */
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

inline void header_cache_token_load(pp::Ptok *t,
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
            t->s = port::intern_ents[h->spelling].s;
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
    alignas(16) uint64_t h;
    uint32_t n,
        element_size; /* elements, element size (1: a blob of n bytes) */
};

inline const char *header_chunk_data(const pp::HeaderCacheChunk *p)
{
    return reinterpret_cast<const char *>(p + 1);
}

struct HeaderCacheVector {
    const pp::HeaderCacheChunk *const *chunks;
    uint32_t chunk_count, n; /* chunks, elements */
};

/* `for (const T *x : header_cache_elements<T>(v))`: the elements of v, whose type is T */
template <typename T> class HeaderCacheElements
{
  public:
    class Iterator
    {
      public:
        Iterator(const pp::HeaderCacheChunk *const *chunk,
                 const pp::HeaderCacheChunk *const *last)
            : chunk(chunk), last(last)
        {
            enter();
        }
        const T *operator*() const
        {
            return at;
        }
        Iterator &operator++()
        {
            if (++at == end) {
                ++chunk;
                enter();
            }
            return *this;
        }
        bool operator!=(const Iterator &other) const
        {
            return chunk != other.chunk;
        }

      private:
        /* the first element of the next chunk that has one */
        void enter()
        {
            while (chunk != last && !(*chunk)->n)
                ++chunk;
            if (chunk == last)
                return;
            at = reinterpret_cast<const T *>(pp::header_chunk_data(*chunk));
            end = at + (*chunk)->n;
        }
        const pp::HeaderCacheChunk *const *chunk;
        const pp::HeaderCacheChunk *const *last;
        const T *at = nullptr;
        const T *end = nullptr;
    };
    explicit HeaderCacheElements(const pp::HeaderCacheVector &v)
        : first(v.chunks), last(v.chunks + v.chunk_count)
    {
    }
    Iterator begin() const
    {
        return {first, last};
    }
    Iterator end() const
    {
        return {last, last};
    }

  private:
    const pp::HeaderCacheChunk *const *first;
    const pp::HeaderCacheChunk *const *last;
};

template <typename T>
HeaderCacheElements<T> header_cache_elements(const pp::HeaderCacheVector &v)
{
    return HeaderCacheElements<T>(v);
}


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
        guard_reads; /* inputs: include guards (v: pp::MacroEntry::defined_only() or 0); checked first */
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
        v; /* PP_HEADER_CACHE_TOUCH_READ: value at entry or pp::MacroEntry::defined_only() */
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
inline constexpr auto PP_HEADER_CACHE_SPELLING_BYTES_MAX = size_t{1} << 28;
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
namespace pp
{

/* warnings on hot paths (__COUNTER__, every #define of a variadic macro, -Wundef): their
   command-line state, once per TU, so the common case (off, no pragmas) is one test */
enum {
    PpWarningC2y,
    PpWarningVariadicMacro,
    PpWarningKeywordMacro,
    PpWarningUndef,
    PpWarningUnusedMacros,
    PpWarningInvalidUtf8,
    PpWarningCount
};

struct Recording {
    int on; /* n > 0 */
    int level_count,
        uncacheable_levels; /* levels; levels [0, nbad) are not cacheable */
    int uncacheable_line;
    uint32_t serial;
    pp::HeaderCacheLevel levels[PP_HEADER_CACHE_LEVEL_MAX];
    pp::HeaderCacheTouchRecord *touches;
    uint32_t touch_count;
    pp::HeaderCacheOnceMark *once_marks;
    uint32_t once_mark_count;
    pp::HeaderCacheCounterPosition *counter_positions;
    uint32_t counter_position_count;
    pp::HeaderCacheCounterRead *counter_reads;
    uint32_t counter_read_count;
    pp::HeaderCacheRecordedSegment *segments;
    uint32_t segment_count;
    pp::HeaderCacheRecordedChild *
        children; /* child entries, in order (their reads and writes are theirs) */
    uint32_t child_count;
    uint32_t *child_exclusions;
    uint32_t child_exclusion_count;
    pp::HeaderCacheLookup *lookups; /* the levels' own lookups (hlook) */
    uint32_t lookup_count;
    pp::HeaderCacheCounterProvenance
        *counter_provenance; /* indexed by ptok.ctr */
    uint32_t counter_provenance_count;
    pp::Ptok *tokens; /* tokens handed out (token mode) */
    uint32_t token_count;
    char *spellings; /* their spellings that live in per-TU memory */
    size_t spelling_bytes;
};

enum class LineMarkSystem : uint8_t { None, System, User };
struct LineMark {                 /* #line / GNU line markers */
    uint32_t file, offset;        /* in fent fe, from byte offset off on */
    uint32_t physical_line, line; /* physical line pline is line */
    const char *name;             /* presumed file name, or NULL */
    uint32_t name_length;
    /* a line marker with a file name: its lines are a system header's (flag 3)
       or not; None: as before it (#line) */
    pp::LineMarkSystem system;
    /* OPTIMIZATION: a module file's text has thousands, and each declaration
       of it asks for its file.  The mark before this one in its file, one
       further back, and how many there are before it: line_mark_at finds one
       in a logarithm of steps (a mark's number + 1, 0: none) */
    uint32_t previous, jump, depth;
};
inline constexpr uint32_t LINE_MARKS_MAX = 1u << 20;

/* -verify: a conditional group nothing was read of, by offsets in its file */
struct SkippedGroup {
    uint32_t file, from, to;
};

struct MacroDefineRecord;
/* -Wunused-macros: a macro of the main file that nothing has used yet */
struct UnusedMacro {
    uint32_t id, loc;
};
/* pp::prefix_track's records: what the prefix includes and defines where.
   The lists are linked through index + 1, 0 their end.  A file has a record
   for each time it was entered (one without a guard is entered again, and
   includes and defines other things each time); the first is the one
   prefix_file_find gives. */
struct PrefixLink {
    uint32_t item, next; /* an edge's included file, or a macro's name;
                            prefix_no_record: a file named, not included */
    const char *path;    /* an edge's: the file as that #include spelled it */
    uint8_t entered;     /* an edge's: the file was read there, not skipped
                            (one only named: it is a system header) */
    uint32_t at;         /* an edge's: the location behind that #include */
    pp::PrefixWithin within; /* an edge's: prefix_within there */
};
struct PrefixFile {
    const lex::File *file;
    const char *path;
    uint32_t includes; /* a PrefixLink list */
    uint32_t macros;   /* a PrefixMacroEffect list */
    uint8_t system, hidden;
    uint8_t entered;   /* the first record: the file was entered */
    uint32_t order;    /* shown as the unit's order-th, 0: not shown */
    uint8_t unguarded; /* no guard and no #pragma once: read each time */
    uint8_t showing;   /* what it did is being done (prefix_record_run) */
    /* the records of one file are a list, by index + 1: its first, and in
       that its last */
    uint32_t first, next, last;
    uint32_t visited;       /* prefix_record_runs: PrefixState::visit_serial */
    uint32_t include_count; /* its #include lines run so far (tracking) */
    /* shown: how many tokens the unit had made by then; and the first of
       PrefixState::orders that is its */
    uint32_t position, orders;
    /* prefix_within where the record was read, and the `sys` of that */
    pp::PrefixWithin within;
    uint8_t within_system;
    /* what of it it goes by; it has a pop_macro of what
       it did not push; it has an #include_next */
    pp::PrefixDeclares declares;
    uint8_t pops, asks_next;
    uint8_t only_macros;       /* it made no token */
    uint8_t reads_diagnostics; /* a system header (prefix_diagnostics_read) */
    pp::PrefixWithin shown_within; /* the unit's around it */
    uint8_t names_path;            /* something of it says what its path is */
    const char *shown_path;        /* shown: as the unit spells it there */
    uint8_t other_path;            /* ... and it is or was not `path` */
    uint32_t pushed;               /* how many macros were pushed before it */
};
/* a record read a macro: what it was then (null: not defined), and how many
   #include lines the record had run by then */
struct PrefixMacroRead {
    uint32_t reader; /* the record, its index */
    uint32_t id;
    uint32_t step;
    uint32_t definer; /* the record that had defined it, + 1; 0: none */
    const pp::Macro *macro;
    bool operator==(const PrefixMacroRead &) const = default;
    /* read by the condition of an #if whose one group is nothing but
       #define lines of this macro (libc++'s `#if !defined(X)`, `#define X`,
       `#endif`): the condition's value changes nothing but whether those
       lines run */
    bool defines_only;
    /* read by the #ifndef of a PrefixDeclaredOnce */
    bool declares_once;
};
/* An #ifndef X (or #if defined A && !defined X) whose group is typedefs and
   `#define X`, in several files:
   glibc's `#ifndef __pid_t_defined`, `typedef __pid_t pid_t;`.  Whichever
   file comes first declares the name, so each record has its group run,
   as if it came first: a typedef declared again is the same one, and the
   unit has it from any of the files it reaches. */
struct PrefixDeclaredOnce {
    uint32_t id;
    uint64_t text; /* the group's tokens, hashed: the same in each file */
    const pp::Macro *macro;
    bool otherwise; /* X is also defined or undefined elsewhere, or a group
                       is not at file scope (prefix_declared_in_scope) */
};
/* a PrefixDeclaredOnce's group in one file, by location */
struct PrefixOnceGroup {
    uint32_t once, from, to;
};
/* a record defined a macro (or undefined it: null), after `step` of its
   #include lines; a record's are a list, the last first */
struct PrefixMacroEffect {
    uint32_t id, next, step;
    const pp::Macro *macro;
    /* the record's first of this macro after that step */
    bool first;
};
/* what a macro was before the first record changed it */
struct PrefixMacroBefore {
    uint32_t id;
    const pp::Macro *macro;
};
/* in the context's permanent region */
template <typename T>
using PermanentVector = common::vector<T, common::RegionAllocator>;
struct PrefixState {
    uint32_t tokens_seen; /* by prefix_declares */
    /* a file whose path was named, and is another to the unit; or null */
    const char *path_misread;
    pp::PermanentVector<pp::PrefixFile> files;
    pp::PermanentVector<pp::PrefixLink> links;
    uint32_t last_file; /* the one found last */
    uint32_t last_link; /* the #include being run: its link, 0 none */
    /* by identifier: the record that defined or undefined the macro last,
       + 1 */
    pp::PermanentVector<uint32_t> definer;
    pp::PermanentVector<uint32_t> last_effect; /* its last of `effects`, + 1 */
    pp::PermanentVector<pp::PrefixMacroEffect> effects;
    /* the macros the records changed, each as it was before the first */
    pp::PermanentVector<pp::PrefixMacroBefore> before;
    pp::PermanentVector<uint8_t> touched; /* by identifier: in `before` */
    pp::PermanentVector<pp::PrefixMacroRead> reads;
    /* the reads noted last, by a hash: most are of the same few again */
    pp::PrefixMacroRead recent[256];
    /* the macro of the condition being evaluated, when its #if is of that
       kind (PrefixMacroRead::defines_only); 0: none */
    uint32_t condition_defines;
    pp::PermanentVector<pp::PrefixDeclaredOnce> declared_once;
    pp::PermanentVector<pp::PrefixOnceGroup> once_groups;
    /* X while the condition of its #ifndef is evaluated, and until its
       group's #define; 0: none */
    uint32_t condition_declares, group_declares;
    uint32_t shown_count, visit_serial;
    /* by record and step (PrefixFile::orders + step): the unit reaches the
       text between two #include lines of the record as its n-th such, 0 not */
    pp::PermanentVector<uint32_t> orders;
    uint32_t order_count;
    /* from prefix_hide on: `reads` by reader and step, record i's from read_start[i]
       to read_start[i + 1] */
    pp::PermanentVector<uint32_t> read_start;
    /* ... and apart, by reader: the names a record met that were no macro and
       that no record defines, which only the unit's own macros make one */
    pp::PermanentVector<uint32_t> plain_names, plain_start;
    /* by identifier: the prefix_effects_apply that set it last */
    uint32_t *applied;
    uint32_t apply_serial;
    /* a macro that a record shown had read otherwise than the unit has it
       there, 0 none */
    uint32_t misread;
    bool hiding;
    /* a bit per identifier below hidden_ids: a hidden file's include guard,
       which stays defined (the file is not read again) */
    uint64_t *hidden_macros;
    uint8_t *guards; /* by identifier: a file's include guard */
    uint32_t hidden_ids;
    uint32_t first_macro; /* the first hidden macro used, 0: none */
    /* a bit per identifier below hidden_ids: the unit has defined or
       undefined a macro of that name, outside the prefix's files; and
       whether any */
    uint64_t *unit_macros;
    bool unit_macros_any;
    pp::PermanentVector<const char *> read; /* prefix_file_names */
    pp::PrefixShown shown;                  /* pp::prefix_shown_set's */
    void *shown_context;
    pp::PrefixAround around;          /* pp::prefix_around_set's */
    pp::PrefixWithin included_within; /* at the #include being run */
    uint8_t included_system;
    bool unbalanced; /* pp::prefix_unbalanced */
};
/* a header that waits for a name (contained.cpp) */
struct ContainedHeader {
    const lex::File *file;
    const char *path;
    int32_t directory;
    uint32_t space;      /* the namespace its names are in */
    uint32_t first, end; /* of Contained::names */
    uint32_t letters;    /* that integer literals of its end with, a bit each */
    bool whole;          /* all of the namespace */
    bool waits;
};
struct Contained {
    bool on;         /* there has been a #pragma vroom contains */
    bool next;       /* ... the last, and the #include behind it comes */
    bool everything; /* a file may name anything */
    std::string_view library; /* its directory */
    pp::PermanentVector<pp::ContainedHeader> headers;
    pp::PermanentVector<uint32_t> names;
    /* what the program's files have: by identifier, in bits; the
       name::name pairs; and as ContainedHeader::letters */
    pp::PermanentVector<uint8_t> identifiers;
    common::unordered_set<uint64_t> qualified;
    common::unordered_set<const lex::File *> looked;
    uint32_t letters;
};
struct Context {
    pp::PrefixState *prefix;  /* null: no shared prefix */
    port::JobRegion *regions; /* pp_open's, pp_close's */
    pp::MacroEntry *macro_directory[PP_MACRO_DIRECTORY_SIZE];
    const pp::Opts *options;
    uint32_t main_file_index; /* files[] of the main file (main_enter) */
    /* where the locations behind a precompiled header's begin, 0: it is still
       being read, or there is none */
    uint32_t precompiled_end;
    /* LaterMain::definitions as a file, or null: no dependency */
    const lex::File *later_definitions;
    pp::PermanentVector<pp::UnusedMacro> unused_macros;
    /* C++20: identifiers that are no macro have more to
       do (identifier_hooks_run), and so for the files of a prefix_track;
       one test for the others */
    bool identifier_hooks;
    pp::Contained contained;
    /* cxx_token_next's look ahead */
    pp::Ptok cxx_ahead;
    bool cxx_has_ahead;
    uint32_t cxx_expansion, cxx_ahead_expansion; /* of the last token read */
    uint32_t cxx_expansion_end, cxx_ahead_expansion_end;
    /* the last invocation of a function-like macro in a file: its name, and
       its closing parenthesis, where the tokens it makes are */
    uint32_t invocation_name = 0;
    uint32_t invocation_end = 0;
    /* the file entries that spelled the last ones, most recent first, while
       file_count is cxx_spelling_file_count */
    std::array<uint32_t, 4> cxx_spelling_files;
    uint32_t cxx_spelling_file_count;
    pp::PpContext *contexts;
    int context_depth, file_context_count;
    common::Region permanent_region, temporary_region;
    bool
        temporary_held; /* the consumer holds earlier tokens: tmp is not reset (pp_temporary_hold) */
    pp::Ptok *scratch_tokens; /* scratch token stack */
    size_t scratch_token_count;
    pp::FileEntry *files;
    uint32_t file_count, next_location_base;
    uint64_t tokens_delivered; /* tokens pp_token_next delivered */
    uint64_t tokens_skipped; /* tokens of regions pp_top_region_skip dropped */
    pp::Topev *top_events; /* top-level region events (pp_top_events) */
    uint32_t top_event_count;
    uint8_t top_events_full, top_region_recording;
    const void *
        header_cache_last_entry; /* the entry pp_header_cache_entry_apply applied last */
    uint8_t
        owed_spacing; /* SOL/SPACE owed to the next token (empty expansions) */
    uint8_t
        token_unrecorded; /* the token pp_token_raw_next() just gave came from a norec replay */
    int argument_preexpansion; /* in argument pre-expansion */
    diag::Engine diagnostics;
    unsigned counter_value;
    pp::PermanentVector<const lex::File *> once_files;
    struct {
        uint32_t id;
        const pp::Macro *m;
    } *pushed_macros;
    uint32_t pushed_macro_count;
    pp::PermanentVector<pp::MacroDefineRecord>
        macro_definition_sites; /* every #define's site, by name (built for a macro note) */
    uint32_t macro_definition_site_files;
    const void *warning_cache_options; /* the options wc[] was computed for */
    bool warning_cache
        [pp::PpWarningCount]; /* -pedantic warnings on hot paths: on (command line) */
    const lex::File *builtin_file; /* "<built-in>", shared (text_file_share) */
    const char *base_file_name;
    uint32_t base_file_name_length;
    /* pp::names_time_or_main */
    bool time_or_main_named;
    pp::LineMark *line_marks;
    uint32_t line_mark_count;
    pp::PermanentVector<pp::SkippedGroup> verify_skipped; /* -verify */
    bool open_failed; /* the main file could not be entered */
    int in_directive; /* evaluating a directive's tokens (#if, #include, #line) */
    int collecting_arguments; /* in pp_macro_arguments_collect(): directives are inside macro arguments */
    uint32_t collecting_location,
        collecting_name; /* the outermost macro collecting: its name token, id */
    /* -E text (pp_text_render) */
    char *output;
    size_t output_length, output_capacity;
    unsigned output_column;
    /* the last token printed, for clang's AvoidConcat: kind, an identifier "L", '.' before it, its end */
    uint8_t previous_kind, previous_is_wide_prefix, previous_after_period;
    const char *previous_end;
    uint8_t line_start_name_active, directive_on_line, comment_starts_line;
    /* cmt_sol: -C, an empty expansion began the line: a comment next starts it */ /* edir: a directive was printed on this line (clang's EmittedDirectiveOnThisLine) */
    uint32_t output_line;
    bool embed_runs; /* pp::embed_runs() */
    uint8_t embed_space_pending, embed_tail;
    /* -E after #embed: pending, tokens were suffix()/if_empty() */ /* -E: the previous token was #embed's last byte */
    uint8_t output_text_mode;
    /* pp_text_render: track lines for the printer */ /* clang's CurLine: the presumed line the output is on */
    int line_start_context_depth;
    uint32_t expansion_location;
    uint32_t
        line_start_location; /* the source macro name a line starts with: expanded tokens' column */
    /* -E without -P: GNU line markers */
    uint8_t markers_on, marker_builtin_printed,
        marker_is_system; /* on; <built-in>'s block printed; the current file is a system header */
    uint32_t marker_predefine_count,
        marker_builtin_line; /* predefined macros before the command line (+1); <built-in>'s line */
    const char *marker_file_name; /* the current file's presumed name */
    uint32_t marker_file_name_length;
    struct DefineEvent {
        uint32_t id;
        const pp::Macro *m;
    };
    common::vector<DefineEvent>
        define_events; /* -dD: <built-in>'s #define/#undef, until printed */
    int define_events_printed;
    /* header cache */
    int header_cache_on; /* on (pp_text_render or pp_token_next, not disabled) */
    int output_mode; /* 0 unset, 1 text (pp_text_render), 2 tokens (pp_token_next) */
    uint32_t
        options_signature; /* base signature (PP_HEADER_CACHE_NONE: no cache) */
    uint32_t *search_path_signatures; /* search path prefix ids, [0, ndirs] */
    pp::Recording recording;
    uint64_t *recording_stamps
        [PP_MACRO_DIRECTORY_SIZE]; /* per id: serial << 32 | index in rec.touches */
    struct {
        const void *e;
        uint32_t gen, ok;
    } child_verdicts
        [4096]; /* child entry verdicts in one pp_header_cache_entry_serve */
    uint32_t child_verdict_generation;
    size_t entry_bytes;           /* what the entry being published allocated */
    const void *blob_cache[4096]; /* recent spelling blobs, by hash */
    const char *punctuator_blobs[256]; /* punctuator spelling blobs, by kind */
    const pp::HeaderCacheChunk *chunk_cache_by_hash[4096];
    const pp::HeaderCacheChunk *chunk_cache_by_ids[4096];
    /* recent chunks, by (first id, last id, length) */ /* recent chunks, by hash (most repeats are a child's) */
};


/* ---------------- header cache: recording reads and writes ---------------- */


void warning_cache_fill(pp::Context *p);

/* comment-encoding.cpp: -Winvalid-utf8 for the comments of c's file that were
   not read yet and begin before `to`; the next time begins at `next` */
void comment_encoding_check(pp::Context *p, const pp::PpContext *c,
                                  uint32_t to, uint32_t next);
/* ... before the group that is skipped after the token `after`, up to the
   directive at the token `before` */
void comment_encoding_skip(pp::Context *p, const pp::PpContext *c,
                                 uint32_t after, uint32_t before);

/* macro.cpp: called while there are unused_macros */
void unused_macro_used(pp::Context *p, uint32_t id);
/* id's definition ends (#undef, another #define): warn if nothing used it */
void unused_macro_end(pp::Context *p, uint32_t id);
void unused_macros_report(pp::Context *p);

/* false: warning k cannot be reported in this TU (off on the command line, no pragmas) */
inline bool warning_is_possible(pp::Context *p, int k)
{
    if (p->warning_cache_options != p->options)
        pp::warning_cache_fill(p);
    return p->warning_cache[k] || p->diagnostics.pragma_enabling_count;
}

/* ---------------- #if expressions ---------------- */

struct IfValue {
    uint64_t v;
    bool u;
};

/* cxx-token.cpp: whether `suffix`, touching a literal of `kind`, is that
   literal's ud-suffix in language mode `cxx` ([lex.ext]) */
bool literal_suffix(int cxx, int kind, const char *suffix, size_t n);
/* ... and whether the identifier t, just read, is one, so no macro's name */
bool literal_suffix_touches(const pp::Context *p, const pp::Ptok *t);
/* cxx-token.cpp: whether `s`, a literal of `kind` with what ## put after it,
   is one user-defined literal ([cpp.concat]/3, [lex.ext]) */
bool pasted_literal(int cxx, int kind, const char *s, size_t n);

/* ---------------- across files ---------------- */
/* translation-unit.c */
void *address_space_reserve(size_t n);
inline int unsigned_format(char *b, unsigned long long v);
/* next-token.c */
bool token_spelling_equals(const lex::File *f, const lex::Token *v,
                                 const char *s);
void header_cache_mode_set(pp::Context *p, int mode);
/* file.c */
extern std::atomic<size_t> shared_region_used;
void *shared_allocate(size_t n);
const char *shared_base();
const pp::Skeleton *skeleton_get(const lex::File *f, bool *fresh);
/* the offset at which the line of `off` starts, from the line table alone */
uint32_t file_line_start_of_offset(const lex::File *f,
                                         const pp::Skeleton *cfi, uint32_t off);
/* before e's text is read to be shown, where the lexer may have given it
   back (lex::cache_contents_release): read again, or blank lines when the
   file is no longer what was read */
void file_text_need(const pp::FileEntry *e);
uint32_t file_line_of_offset(const lex::File *f, const pp::Skeleton *cfi,
                                   uint32_t off);
/* header-cache-store.c */
void *header_cache_allocate(pp::Context *p, size_t n);
pp::HeaderCacheVector header_cache_vector_store(pp::Context *p,
                                                      const void *a, uint32_t n,
                                                      uint32_t esz);
const void *header_cache_blob_get(pp::Context *p, const void *s,
                                        size_t n);
/* text-output.c: line markers, comments, the output buffer */
bool output_line_move(pp::Context *p, uint32_t line, bool req);
void output_newline(pp::Context *p);
void comments_flush(pp::Context *p, pp::PpContext *c, const char *upto);
VCOLD void comments_skip_to(pp::Context *p, const pp::Ptok *rp);
const char *comment_line_end(const char *s);
unsigned token_column(const pp::Context *p, uint32_t loc);
void output_file_change(pp::Context *p, const pp::PpContext *from,
                              int enter);
void line_marker_builtin_count(pp::Context *p);
void line_marker_file_enter(pp::Context *p, const pp::FileEntry *e);
void line_marker_file_rename(pp::Context *p, const char *name,
                                   uint32_t nlen, uint32_t line);
extern thread_local char *output_spare;
extern thread_local size_t output_spare_capacity;
void output_reserve(pp::Context *p, size_t n);
inline void output_append(pp::Context *p, const char *s, size_t n);
inline void output_append_character(pp::Context *p, char ch);
/* macro-keyword.cpp: -Wkeyword-macro of the C++ macro `m` defined at `loc` */
void macro_keyword_warn(pp::Context *p, const pp::Macro *m, uint32_t loc);
uint32_t location_line(const pp::Context *p, uint32_t loc);
const char *location_presumed_name(const pp::Context *p, uint32_t fe,
                                         uint32_t loc, uint32_t *len);
bool location_is_object_macro(pp::Context *p, uint32_t loc);
void directive_extra_token_warn(pp::Context *p, const pp::PpContext *c,
                                      uint32_t name, uint32_t i);
pp::LineMark *line_mark_add(pp::Context *p, uint32_t file, uint32_t offset);
const pp::FileEntry *location_file_entry(const pp::Context *p,
                                               uint32_t loc);
bool location_is_valid(const pp::Context *p, uint32_t loc,
                             const pp::FileEntry **e);
/* source-map.cpp: what the diagnostics engine asks; its context is the pp::Context */
extern const diag::SourceMap diagnostic_source_map;
bool fixit_is_in_macro(const pp::Context *p, uint32_t b, uint32_t e);
void expansion_notes_adjust(pp::Context *p, diag::Record *top,
                                  diag::Record *d);
/* include.c: dependencies */
uint8_t include_system_kind(pp::Context *p, int32_t sdir);
void dependency_add(pp::Context *p, const char *path, uint8_t sys);

/* macro-dump.c: -dD */
void macro_define_event_record(pp::Context *p, uint32_t id,
                                     const pp::Macro *m, bool builtin);
void macro_define_events_flush(pp::Context *p);

/* macro table: inline, below */
inline pp::MacroEntry macro_table_get(const pp::Context *p, uint32_t id);
inline pp::MacroEntry *macro_table_slot(pp::Context *p, uint32_t id);
inline void macro_table_set(pp::Context *p, uint32_t id,
                                   const pp::Macro *m);
inline void macro_table_disable(pp::Context *p, uint32_t id);
inline void macro_table_enable(pp::Context *p, uint32_t id);
/* header-cache-record.c */
uint64_t *header_cache_stamp_slot(pp::Context *p, uint32_t id);
inline pp::HeaderCacheTouchRecord *
header_cache_touch(pp::Context *p, uint32_t id, bool *isnew);
inline void header_cache_touch_read(pp::Context *p, uint32_t id,
                                           pp::MacroEntry v, uint32_t g);
inline void header_cache_touch_write(pp::Context *p, uint32_t id);
VNOINLINE void header_cache_read_record(pp::Context *p, uint32_t id,
                                              pp::MacroEntry e, int def);
uint16_t header_cache_counter_provenance_new(pp::Context *p, uint32_t val,
                                                   uint32_t off, uint32_t len,
                                                   uint16_t next);
uint16_t header_cache_counter_provenance_chain(pp::Context *p, uint16_t a,
                                                     uint32_t d, uint16_t tail);
VNOINLINE void header_cache_counter_read_record(pp::Context *p,
                                                      const pp::Ptok *t,
                                                      pp::MacroEntry e);
inline pp::MacroEntry macro_read_token(pp::Context *p, const pp::Ptok *t,
                                              int def);
inline pp::MacroEntry macro_read(pp::Context *p, uint32_t id);
inline bool macro_is_defined(pp::Context *p, uint32_t id);
inline bool macro_guard_is_defined(pp::Context *p, uint32_t id);
void macro_define_record(pp::Context *p, uint32_t id, const pp::Macro *m);
/* translation-unit.cpp: a shared prefix's records, while p->prefix is set */
void prefix_entered(pp::Context *p, const pp::PpContext *c);
/* the condition of directive d of c's file is about to be evaluated; true:
   its group is run whatever that gives (PrefixDeclaredOnce) */
bool prefix_condition(pp::Context *p, const pp::PpContext *c,
                            const pp::DirectiveSpan *d);
void prefix_reached(pp::Context *p, const lex::File *f, const char *path,
                          uint8_t sys, int32_t sdir, bool skipped);
void prefix_included(pp::Context *p, const pp::PpContext *from,
                           const lex::File *to, const char *path, uint8_t sys,
                           int32_t sdir);
/* the current file has an #include_next or __has_include_next */
void prefix_asks_next(pp::Context *p);
/* a pop_macro of id is run */
void prefix_pops(pp::Context *p, uint32_t id);
/* the file of c, included, ends */
void prefix_left(pp::Context *p, const pp::PpContext *c);
void prefix_named(pp::Context *p, const pp::PpContext *from,
                        const char *path, uint8_t sys);
bool macro_is_same(const pp::Macro *a, const pp::Macro *b);
void prefix_macro_defined(pp::Context *p, uint32_t id,
                                const pp::Macro *now);
void prefix_macro_read(pp::Context *p, uint32_t id,
                             const pp::Macro *macro);
/* ... one of the files of a prefix_track met the name: whatever it is there
   (null: no macro), it has to be in a unit that includes the file */
void prefix_name_read(pp::Context *p, uint32_t id,
                            const pp::Macro *macro);
/* macro id is defined in the table alone: it is the guard of a file that
   prefix_hide hid and the unit has not reached */
bool prefix_macro_is_hidden(const pp::Context *p, uint32_t id);
/* header-cache-statistics.c */
extern pp::HeaderCacheStatisticsCounters header_cache_statistics;
/* header-cache-key.c */
extern size_t header_cache_memory_limit;
/* clang's __is_target_*(operand): query a pp::PpBuiltinIsTarget* */
int target_query_answer(const pp::Opts *options, int query,
                              const char *operand);
bool header_cache_signatures_get(const pp::Opts *o, uint32_t *sig,
                                       uint32_t *psig);
pp::HeaderCacheKey *header_cache_key_get(uint32_t sig, const lex::File *f,
                                               int32_t sdir, uint32_t nfile,
                                               const char *spath, uint8_t sys,
                                               bool make);
/* token.c */
inline void token_fill_from_lexer(pp::Ptok *t, const lex::Token *v,
                                         const char *src, uint32_t loc);
const char *token_spell(const pp::Ptok *t, char *buf, size_t *len);
/* the bytes of a line splice at s[i] (n: the end); 0: none */
size_t splice_length(const char *s, size_t i, size_t n);
char *token_spell_to(char *dst, const pp::Ptok *t);
inline char *token_spell_to_padded(char *dst, const pp::Ptok *t);
inline void scratch_token_push(pp::Context *p, const pp::Ptok *t);
pp::Ptok *scratch_tokens_take(pp::Context *p, size_t base, uint32_t *n);
inline pp::PpContext *context_push(pp::Context *p);
void context_tokens_push(pp::Context *p, const pp::Ptok *t, uint32_t n,
                               uint32_t mid, uint8_t first, int barrier);
void context_directive_line_push(pp::Context *p, const pp::PpContext *fc,
                                       uint32_t b, uint32_t e);
void context_pop_to(pp::Context *p, int d);
/* header-skip.c */
void top_event_record(pp::Context *p, const void *e, uint32_t base,
                            unsigned ctr, uint8_t end, uint8_t hit);
/* token.c */
VNOINLINE void token_raw_next(pp::Context *p, pp::Ptok *t);
inline VALWAYS_INLINE bool
token_raw_plain_next(pp::Context *p, pp::PpContext *c, pp::Ptok *t);
VNOINLINE void token_raw_pop(pp::Context *p, pp::Ptok *t);
inline VALWAYS_INLINE void token_raw_fast_next(pp::Context *p,
                                                      pp::Ptok *t);
VNOINLINE void token_expanded_next_slow(pp::Context *p, pp::Ptok *t,
                                              pp::MacroEntry e);
inline VALWAYS_INLINE void token_expanded_next(pp::Context *p,
                                                      pp::Ptok *t);
/* expand.c */
void macro_note_at(pp::Context *p, const pp::Macro *m, uint32_t before,
                         const char *msg);
bool kind_is_string_literal(int k);
extern const common::IndexedTable<uint8_t, 256> identifier_character_table;
inline bool character_is_identifier(unsigned char c);
int macro_expand(pp::Context *p, const pp::Macro *m, pp::Ptok *t);
/* builtin.c */
const pp::PpContext *file_context_current(const pp::Context *p);
bool header_name_read(pp::Context *p, char *buf, size_t cap, size_t *len,
                            bool *angled, pp::Ptok *t);
int builtin_macro_expand(pp::Context *p, const pp::Macro *m, pp::Ptok *t);
/* ifexpr.c */
pp::IfValue number_parse(pp::Context *p, const pp::Ptok *t);
bool if_evaluate(pp::Context *p, const pp::PpContext *fc, uint32_t b,
                       uint32_t e);
bool if_tokens_evaluate(pp::Context *p, const pp::Ptok *t, uint32_t n,
                              uint64_t *v, bool *negative);
/* include.c: pstrdup, used by embed.c; embed.c: #embed */
char *string_copy(pp::Context *p, const char *s, size_t n);
void embed_run(pp::Context *p, pp::PpContext *c, uint32_t b, uint32_t e,
                     uint32_t loc, uint32_t nloc);
int embed_has_query(pp::Context *p, const pp::PpContext *fc,
                          uint32_t loc);
/* directive.c */
const char *define_parse(const lex::Token *vt, uint32_t b, uint32_t e,
                               pp::Macro *m, void *(*mem)(void *, size_t),
                               void *mc, uint32_t *eoff);
void *memory_permanent_allocate(void *a, size_t n);
void *memory_shared_allocate(void *a, size_t n);
/* macro.c */
extern const lex::Token macro_empty_body[1];
void macro_define(pp::Context *p, pp::PpContext *c, uint32_t b,
                        uint32_t e);
/* include.c */
const lex::File *path_try(const pp::Opts *o, const char *path,
                                size_t len);
const lex::File *include_find(pp::Context *p, const pp::PpContext *from,
                                    const char *name, size_t nlen, bool angled,
                                    bool next, int32_t *sdir, const char **path,
                                    const pp::IncludeAnswer **ie);
bool header_cache_lookups_match(pp::Context *p,
                                      const pp::HeaderCacheEntry *e);
/* header-cache-key.c: the #pragma once set; header-cache-validate.c; header-cache-serve.c */
int once_file_find(const pp::Context *p, const lex::File *f);
void once_file_add(pp::Context *p, const lex::File *f);
bool header_cache_region_is_allowed(const pp::Context *p);
bool header_cache_entry_is_valid(pp::Context *p,
                                       const pp::HeaderCacheEntry *e);
void header_cache_text_serve(pp::Context *p,
                                   const pp::HeaderCacheEntry *e,
                                   unsigned base);
inline void header_cache_text_start(pp::Context *p, uint8_t sol);
/* header-cache-serve.c, header-cache-record.c, header-cache-publish.c */
bool header_cache_serve_child(pp::Context *p, pp::PpContext *c);
void header_cache_serve_token(pp::Context *p, pp::PpContext *c,
                                    pp::Ptok *t);
void header_cache_token_record(pp::Context *p, const pp::Ptok *t);
bool header_cache_entry_serve(pp::Context *p, pp::HeaderCacheKey *k);
extern thread_local pp::Ptok *recording_spare_tokens;
extern thread_local char *recording_spare_spellings;
extern thread_local pp::RecordingSpareBufferSet recording_spare_buffers;
void header_cache_region_begin(pp::Context *p, pp::HeaderCacheKey *k);
void header_cache_region_end(pp::Context *p);
void header_cache_child_attach(pp::Context *p,
                                     const pp::HeaderCacheEntry *e);
/* include.c */
void file_enter(pp::Context *p, const lex::File *f, const char *path,
                      int32_t sdir);
void include_run(pp::Context *p, pp::PpContext *c, uint32_t b, uint32_t e,
                       int kind, uint32_t loc);
/* verify.cpp: the lines after token `after` and before token `before` of the
   file being read are skipped */
VCOLD void verify_skip(pp::Context *p, const pp::PpContext *c,
                             uint32_t after, uint32_t before);
/* directive.c */
/* translation-unit.cpp: a text of the TU's own, lexed */
uint32_t lexing_dialect(const pp::Opts *o);
const lex::File *lexing_convert(const pp::Opts *o, const lex::File *f);
const lex::File *file_convert(const pp::Opts *o, const lex::File *f);
/* A text that many TUs of the process have (the predefines, the command line's
   macros): lexed once for its bytes and the options that lexing depends on, and
   kept, as a file of the disk is.  `name` is a literal */
const lex::File *text_file_share(pp::Context *p, const char *name,
                                       const char *text, size_t n);
void text_file_lex(pp::Context *p, lex::File *f, const char *name,
                         const char *text, size_t n);
/* contained.cpp */
void contained_pragma_run(pp::Context *p, const char *s, const char *e);
bool contained_enters(pp::Context *p, const lex::File *f, const char *path,
                      int32_t directory);
bool contained_file_names(pp::Context *p, const lex::File *f, const char *path,
                          int32_t directory, uint8_t system);
void contained_enter(pp::Context *p);
bool contained_cached_is_valid(pp::Context *p, const pp::HeaderCacheEntry *e);
int pragma_run(pp::Context *p, const char *s, size_t n, uint32_t loc,
                     pp::Ptok *out, uint32_t sloc);
int directive_run(pp::Context *p, pp::PpContext *c, pp::Ptok *out);
/* decimal digits of v at b (no terminator); returns the length */
inline int unsigned_format(char *b, unsigned long long v)
{
    char t[24];
    int n = 0;

    do
        t[n++] = static_cast<char>('0' + v % 10);
    while (v /= 10);
    for (int i = 0; i < n; i++)
        b[i] = t[n - 1 - i];
    return n;
}

/* ---------------- macro table ---------------- */

inline pp::MacroEntry macro_table_get(const pp::Context *p, uint32_t id)
{
    const pp::MacroEntry *pg = p->macro_directory[id >> PP_MACRO_PAGE_BITS];

    if (pg) {
        return pg[id & (PP_MACRO_PAGE_SIZE - 1)];
    }
    return {};
}

inline pp::MacroEntry *macro_table_slot(pp::Context *p, uint32_t id)
{
    pp::MacroEntry **pg = &p->macro_directory[id >> PP_MACRO_PAGE_BITS];

    if (!*pg) [[unlikely]] {
        *pg = static_cast<pp::MacroEntry *>(common::region_alloc(
            &p->permanent_region, PP_MACRO_PAGE_SIZE * sizeof(pp::MacroEntry)));
        memset(static_cast<void *>(*pg), 0,
               PP_MACRO_PAGE_SIZE * sizeof(pp::MacroEntry));
    }
    return &(*pg)[id & (PP_MACRO_PAGE_SIZE - 1)];
}

inline void macro_table_set(pp::Context *p, uint32_t id,
                                   const pp::Macro *m)
{
    *pp::macro_table_slot(p, id) = pp::MacroEntry(m);
}

/* id is a macro being expanded: its page exists (it was read, defined) */
inline void macro_table_disable(pp::Context *p, uint32_t id)
{
    pp::MacroEntry &e = p->macro_directory[id >> PP_MACRO_PAGE_BITS]
                                          [id & (PP_MACRO_PAGE_SIZE - 1)];
    e = e.disabled_entry();
}
inline void macro_table_enable(pp::Context *p, uint32_t id)
{
    pp::MacroEntry &e = p->macro_directory[id >> PP_MACRO_PAGE_BITS]
                                          [id & (PP_MACRO_PAGE_SIZE - 1)];
    e = e.enabled();
}

/* the open regions are not cacheable (something in them depends on more than we record); line: the caller's __LINE__
   (GCC up to 15 loses the object of a std::source_location that an imported function has as its default) */
inline void header_cache_region_reject(pp::Context *p, int line)
{
    if (!p->recording.level_count)
        return;
    p->recording.uncacheable_levels = p->recording.level_count;
    p->recording.uncacheable_line = line;
}

/* the innermost level's touch entry for id (new if *isnew) */
inline pp::HeaderCacheTouchRecord *
header_cache_touch(pp::Context *p, uint32_t id, bool *isnew)
{
    uint64_t *s = pp::header_cache_stamp_slot(p, id);
    uint32_t ser = p->recording.levels[p->recording.level_count - 1].serial;

    if (static_cast<uint32_t>(*s >> 32) == ser) {
        *isnew = false;
        return &p->recording.touches[static_cast<uint32_t>(*s)];
    }
    if (p->recording.touch_count == PP_HEADER_CACHE_TOUCH_MAX) [[unlikely]] {
        pp::header_cache_region_reject(p, __LINE__);
        *isnew = false;
        return nullptr;
    }
    *isnew = true;
    p->recording.touches[p->recording.touch_count] =
        VCC_LITERAL(pp::HeaderCacheTouchRecord, id, 0, {}, *s);
    *s = static_cast<uint64_t>(ser) << 32 | p->recording.touch_count;
    return &p->recording.touches[p->recording.touch_count++];
}

/* id read with value v at entry of the innermost level (v: enabled, or pp::MacroEntry::defined_only()) */
inline void header_cache_touch_read(pp::Context *p, uint32_t id,
                                           pp::MacroEntry v, uint32_t g)
{
    bool isnew;
    pp::HeaderCacheTouchRecord *t = pp::header_cache_touch(p, id, &isnew);

    if (!t)
        return;
    if (isnew) {
        t->flags = pp::PpHeaderCacheTouchRead | g;
        t->v = v;
    } else if (v != pp::MacroEntry::defined_only() &&
               (t->flags & pp::PpHeaderCacheTouchRead) &&
               t->v == pp::MacroEntry::defined_only() &&
               !(t->flags & pp::PpHeaderCacheTouchWrite)) {
        t->v =
            v; /* defined-only so far; unwritten, so this is the entry value */
    }
}

inline void header_cache_touch_write(pp::Context *p, uint32_t id)
{
    bool isnew;
    pp::HeaderCacheTouchRecord *t = pp::header_cache_touch(p, id, &isnew);

    if (t)
        t->flags |= pp::PpHeaderCacheTouchWrite | pp::PpHeaderCacheTouchOwn;
}

/* the entry for token t's identifier, as an expansion reads it */
inline pp::MacroEntry macro_read_token(pp::Context *p, const pp::Ptok *t,
                                              int def)
{
    pp::MacroEntry e = pp::macro_table_get(p, t->id);

    if (p->recording.on) [[unlikely]] {
        if (t->ctr)
            pp::header_cache_counter_read_record(p, t, e);
        else
            pp::header_cache_read_record(p, t->id, e, def);
    }
    if (p->prefix) [[unlikely]]
        pp::prefix_name_read(p, t->id, e.macro());
    return e;
}

/* the entry for id, as a macro expansion reads it */
inline pp::MacroEntry macro_read(pp::Context *p, uint32_t id)
{
    pp::MacroEntry e = pp::macro_table_get(p, id);

    if (p->recording.on) [[unlikely]]
        pp::header_cache_read_record(p, id, e, 0);
    if (p->prefix) [[unlikely]]
        pp::prefix_name_read(p, id, e.macro());
    return e;
}

/* is id defined (#ifdef, defined(), include guards) */
inline bool macro_is_defined(pp::Context *p, uint32_t id)
{
    pp::MacroEntry e = pp::macro_table_get(p, id);

    if (p->recording.on) [[unlikely]]
        pp::header_cache_read_record(p, id, e, 1);
    if (!p->unused_macros.empty()) [[unlikely]]
        pp::unused_macro_used(p, id);
    if (p->prefix) [[unlikely]] {
        const pp::Macro *macro = nullptr;
        if (e)
            macro = e.macro();
        /* (the guard of a file the unit has not reached) */
        if (macro && pp::prefix_macro_is_hidden(p, id))
            return false;
        pp::prefix_macro_read(p, id, macro);
    }
    return static_cast<bool>(e);
}

/* an include guard: defined? */
inline bool macro_guard_is_defined(pp::Context *p, uint32_t id)
{
    pp::MacroEntry e = pp::macro_table_get(p, id);

    if (p->recording.on) [[unlikely]]
        pp::header_cache_read_record(p, id, e, 2);
    return static_cast<bool>(e);
}

inline void output_append(pp::Context *p, const char *s, size_t n)
{
    pp::output_reserve(p, n);
    memcpy(p->output + p->output_length, s, n);
    p->output_length += n;
}

inline void output_append_character(pp::Context *p, char ch)
{
    pp::output_reserve(p, 1);
    p->output[p->output_length++] = ch;
}

/* three stores: s, len|id, loc|kind|flags|ctr (little endian) */
inline void token_fill_from_lexer(pp::Ptok *t, const lex::Token *v,
                                         const char *src, uint32_t loc)
{
    uint64_t li, lk;
    uint32_t kf;

    memcpy(&li, &v->len, 8);
    memcpy(&kf, &v->kind, 4);
    kf &= 0xffu | static_cast<uint32_t>(
                      lex::LexTokenFlagLineStart |
                      lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagSpliced |
                      lex::LexTokenFlagRawString | lex::LexTokenFlagNoExpand)
                      << 8; /* ctr = 0 */
    lk = loc | static_cast<uint64_t>(kf) << 32;
    t->s = src + v->off;
    memcpy(&t->len, &li, 8);
    memcpy(&t->loc, &lk, 8);
}

/*
 * pp_token_spell_to() where dst has 16 bytes of room past the spelling: a short clean
 * spelling is copied as 16 bytes (spellings are readable 16 bytes past their
 * end: file text is padded, and so is every spelling pp makes)
 */
inline char *token_spell_to_padded(char *dst, const pp::Ptok *t)
{
    if (!(t->flags & lex::LexTokenFlagSpliced) && t->len <= 16) [[likely]] {
        memcpy(dst, t->s, 16);
        return dst + t->len;
    }
    return pp::token_spell_to(dst, t);
}

inline void scratch_token_push(pp::Context *p, const pp::Ptok *t)
{
    if (p->scratch_token_count == PP_SCRATCH_TOKENS_MAX) [[unlikely]]
        diag::report_at(&p->diagnostics, 0, "fatal error", "macro expansion too large");
    p->scratch_tokens[p->scratch_token_count++] = *t;
}

inline pp::PpContext *context_push(pp::Context *p)
{
    pp::PpContext *c;

    if (p->context_depth == PP_CONTEXT_MAX) [[unlikely]]
        diag::report_at(&p->diagnostics, 0, "fatal error", "macro expansion or #include nesting too deep");
    c = &p->contexts[p->context_depth++];
    memset(c, 0, offsetof(pp::PpContext, lex_file));
    return c;
}

/* the next token of the top context if it is plain (nothing owed, no directive) */
inline VALWAYS_INLINE bool
token_raw_plain_next(pp::Context *p, pp::PpContext *c, pp::Ptok *t)
{
    if (c->index < c->count && !(c->first_flags | p->owed_spacing)) [[likely]] {
        if (c->type == pp::PpContextTokens) [[likely]] {
            *t = c->tokens[c->index++];
            return true;
        }
        if (c->type == pp::PpContextLexed) {
            const lex::Token *v = &c->lexed_tokens[c->index++];

            uint32_t selected;
            if (c->location_per_token) {
                selected = c->location + v->off;
            } else {
                selected = c->location;
            }
            pp::token_fill_from_lexer(t, v, c->source, selected);
            return true;
        }
        if (c->type == pp::PpContextFile) {
            const lex::Token *v = &c->lexed_tokens[c->index];

            if (!((v->flags & lex::LexTokenFlagLineStart) &&
                  v->kind == lex::LexTokenHash)) [[likely]] {
                c->index++;
                pp::token_fill_from_lexer(t, v, c->source,
                                          c->location + v->off);
                return true;
            }
        }
    }
    return false;
}

/* pp_token_raw_next(), inline: a macro context's next token with nothing owed (most tokens) */
inline VALWAYS_INLINE void token_raw_fast_next(pp::Context *p,
                                                      pp::Ptok *t)
{
    if (pp::token_raw_plain_next(p, &p->contexts[p->context_depth - 1], t))
        [[likely]]
        return;
    pp::token_raw_pop(p, t);
}

/* the next fully expanded token */
void identifier_hooks_run(pp::Context *p, pp::Ptok *t);

inline VALWAYS_INLINE void token_expanded_next(pp::Context *p,
                                                      pp::Ptok *t)
{
    pp::MacroEntry e;

    pp::token_raw_fast_next(p, t);
    if (t->kind != lex::LexTokenIdentifier ||
        (t->flags & pp::PpTokenFlagNoExpand))
        return;
    e = pp::macro_read_token(p, t, 0);
    if (!e) [[likely]] {
        if (p->identifier_hooks) [[unlikely]]
            pp::identifier_hooks_run(p, t);
        return;
    }
    pp::token_expanded_next_slow(p, t, e);
}

bool alternative_token_macro_name(pp::Context *p, uint32_t id,
                                        uint32_t loc);

inline VALWAYS_INLINE void token_next_resetting_temporary(pp::Context *p,
                                                                 pp::Ptok *t)
{
    if (p->context_depth == p->file_context_count && !p->scratch_token_count &&
        !p->temporary_held)
        vregion_truncate(&p->temporary_region,
                         0); /* nothing above file level refers to tmp */
    pp::token_expanded_next(p, t);
}

inline bool character_is_identifier(unsigned char c)
{
    return pp::identifier_character_table[c];
}

/* the first output of the open levels that have none yet starts here */
inline void header_cache_text_start(pp::Context *p, uint8_t sol)
{
    for (int i = p->recording.level_count - 1;
         i >= 0 && !p->recording.levels[i].text_started; i--) {
        p->recording.levels[i].text_started = 1;
        p->recording.levels[i].first_sol = sol;
        p->recording.levels[i].text_at_start = p->output_length;
    }
}

} // namespace pp

} // extern "C++"
