/*
 * Declaration cache: the front end's state after a TU's leading run of
 * top-level headers, kept in memory and shared by the TUs that start the same
 * way (an in-memory chained PCH).
 *
 * The preprocessor reports top-level regions (pp_top_events): headers
 * included from the main file, each identified by its header-cache entry, so
 * that the same entry means the same tokens.  A trie keyed by (entry,
 * __COUNTER__ at its start) holds, per node, how many TUs went through it and,
 * from the second on, a snapshot of the parser state at the declaration
 * boundary right after it.  The state is a function of the token stream, so a
 * TU whose stream starts with the same regions can take the snapshot instead
 * of parsing them: the preprocessor still applies each region (macros,
 * files, counter) and only its token delivery is dropped (pp_top_region_skip).
 *
 * A snapshot is the used part of every per-TU array and of the heap, in 16 KB
 * pages shared with the nearest ancestor's snapshot where equal.  Heap
 * pointers are stored as offsets and locations relative to the first region's
 * location base (the main file comes first in location space, so the bases
 * differ between TUs), which makes snapshots of different TUs comparable.
 * Restoring is a copy and one pass over the location fields.
 *
 * VCC_NODC=1 turns it off; VCC_DC_MAX_MB caps the memory (default 256).
 */
#include <type_traits>
#include <array>
#include "port/memory.h"
#include "port/sync.h"
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frontend/c/ccint.h"
#include "driver/declaration-cache.h"
#include "common/fail.h"

#define DRIVER_SNAPSHOT_PAGE_SIZE ((size_t)16384)
#define DRIVER_SNAPSHOT_LOCATION_RELATIVE                                      \
    (1u                                                                        \
     << 31) /* encoded locations: DRIVER_SNAPSHOT_LOCATION_RELATIVE + (loc - base) */

namespace driver
{

enum {
    DriverSnapshotArrayTypes,
    DriverSnapshotArrayParameters,
    DriverSnapshotArrayTags,
    DriverSnapshotArraySymbols,
    DriverSnapshotArrayNodes,
    DriverSnapshotArrayLists,
    DriverSnapshotArrayIntegerPool,
    DriverSnapshotArrayFloatPool,
    DriverSnapshotArrayStrings,
    DriverSnapshotArrayLabels,
    DriverSnapshotArrayAttributes,
    DriverSnapshotArrayAsmStatements,
    DriverSnapshotArrayScopeStack,
    DriverSnapshotArrayTopLevel,
    DriverSnapshotArrayTopLevelAsm,
    DriverSnapshotArraySpans,
    DriverSnapshotArrayLazyTypes,
    DriverSnapshotArrayLazyFunctions,
    DriverSnapshotArrayLazySymbols,
    DriverSnapshotArrayParentheses,
    DriverSnapshotArrayHeap,
    DriverSnapshotArrayCount
};

struct SnapshotArray {
    size_t bytes;       /* bytes */
    const char **pages; /* ceil(n / DRIVER_SNAPSHOT_PAGE_SIZE) pages */
};

struct Snapshot {
    cc::Context state; /* the scalar state; pointers into the heap as offsets */
    std::array<driver::SnapshotArray, driver::DriverSnapshotArrayCount>
        arrays{};
};

struct SnapshotNode {
    const void *element;
    unsigned counter;
    std::atomic<driver::SnapshotNode *> children;
    driver::SnapshotNode *sibling;
    driver::SnapshotNode *parent;
    std::atomic<uint32_t> visits;
    std::atomic<driver::Snapshot *> snapshot;
};

struct SnapshotRoot;
struct SnapshotRoot {
    uint64_t signature;
    driver::SnapshotNode node;
    driver::SnapshotRoot *next;
};
static std::atomic<SnapshotRoot *> snapshot_roots;

static std::atomic<uint64_t> snapshot_memory_used, snapshot_memory_limit;
static std::atomic<unsigned long> snapshot_take_count, snapshot_restore_count,
    snapshot_region_count;
static int snapshot_disabled;
static std::atomic<uint64_t> snapshot_tokens_skipped;

/* ---------------- the arrays of a cc ---------------- */

static char *snapshot_array_base(const cc::Context *c, int k, size_t *n)
{
    switch (k) {
    case driver::DriverSnapshotArrayTypes:
        *n = c->types.nty * sizeof(cc::Ctype);
        return reinterpret_cast<char *>(c->types.ty);
    case driver::DriverSnapshotArrayParameters:
        *n = c->types.nparams * sizeof(cc::AstQualifiedType);
        return reinterpret_cast<char *>(c->types.params);
    case driver::DriverSnapshotArrayTags:
        *n = c->types.ntag * sizeof(cc::Tag);
        return reinterpret_cast<char *>(c->types.tags);
    case driver::DriverSnapshotArraySymbols:
        *n = c->nsym * sizeof(cc::Sym);
        return reinterpret_cast<char *>(c->syms);
    case driver::DriverSnapshotArrayNodes:
        *n = c->nnode * sizeof(cc::Node);
        return reinterpret_cast<char *>(c->nodes);
    case driver::DriverSnapshotArrayLists:
        *n = c->nlist * sizeof(uint32_t);
        return reinterpret_cast<char *>(c->lists);
    case driver::DriverSnapshotArrayIntegerPool:
        *n = c->nipool * sizeof(I128);
        return reinterpret_cast<char *>(c->ipool);
    case driver::DriverSnapshotArrayFloatPool:
        *n = c->nfpool * sizeof(double);
        return reinterpret_cast<char *>(c->fpool);
    case driver::DriverSnapshotArrayStrings:
        *n = c->nstr * sizeof(Cstr);
        return reinterpret_cast<char *>(c->strs);
    case driver::DriverSnapshotArrayLabels:
        *n = c->nlabel * sizeof(Label);
        return reinterpret_cast<char *>(c->labels);
    case driver::DriverSnapshotArrayAttributes:
        *n = c->nattr * sizeof(Attrs);
        return reinterpret_cast<char *>(c->attr);
    case driver::DriverSnapshotArrayAsmStatements:
        *n = c->nasm * sizeof(AstAsmStatement);
        return reinterpret_cast<char *>(c->asms);
    case driver::DriverSnapshotArrayScopeStack:
        *n = c->nsstack * sizeof(uint32_t);
        return reinterpret_cast<char *>(c->sstack);
    case driver::DriverSnapshotArrayTopLevel:
        *n = c->ntoplevel * sizeof(uint32_t);
        return reinterpret_cast<char *>(c->toplevel);
    case driver::DriverSnapshotArrayTopLevelAsm:
        *n = c->ntlasm * sizeof(uint32_t);
        return reinterpret_cast<char *>(c->tlasm);
    case driver::DriverSnapshotArraySpans:
        *n = c->nnode * sizeof(pp::DiagSpan);
        return reinterpret_cast<char *>(c->span);
    case driver::DriverSnapshotArrayLazyTypes:
        *n = c->nlzt * sizeof(cc::LazyToken);
        return reinterpret_cast<char *>(c->lzt);
    case driver::DriverSnapshotArrayLazyFunctions:
        *n = c->nlzf * sizeof(cc::LazyFunction);
        return reinterpret_cast<char *>(c->lzf);
    case driver::DriverSnapshotArrayLazySymbols:
        *n = c->nlzs;
        return c->lzs;
    case driver::DriverSnapshotArrayParentheses:
        *n = c->nnode * sizeof(*c->paren);
        return reinterpret_cast<char *>(c->paren);
    default:
        *n = static_cast<size_t>(c->hp - c->heap);
        return c->heap;
    }
}

/* ---------------- encoding: heap pointers and locations ---------------- */

struct SnapshotCoder {
    const char *heap; /* the heap the pointers point into */
    size_t heap_size;
    char *target_heap;      /* decoding: the heap they will point into */
    uint32_t location_base; /* location base of the chain */
    bool failed;
};

static void *snapshot_pointer_encode(driver::SnapshotCoder *k, const void *p)
{
    if (!p)
        return nullptr;
    if (static_cast<const char *>(p) < k->heap ||
        static_cast<const char *>(p) >= k->heap + k->heap_size) {
        k->failed = true;
        return nullptr;
    }
    return reinterpret_cast<void *>(
        static_cast<uintptr_t>(static_cast<const char *>(p) - k->heap) + 1);
}

static void *snapshot_pointer_decode(const driver::SnapshotCoder *k,
                                     const void *p)
{
    if (p) {
        return k->target_heap + (reinterpret_cast<uintptr_t>(p) - 1);
    }
    return nullptr;
}

static inline uint32_t snapshot_location_encode(driver::SnapshotCoder *k,
                                                uint32_t l)
{
    if (l < k->location_base)
        return l;
    if (l - k->location_base >= DRIVER_SNAPSHOT_LOCATION_RELATIVE)
        k->failed = true;
    return DRIVER_SNAPSHOT_LOCATION_RELATIVE + (l - k->location_base);
}

static inline uint32_t snapshot_location_decode(const driver::SnapshotCoder *k,
                                                uint32_t l)
{
    if (l >= DRIVER_SNAPSHOT_LOCATION_RELATIVE) {
        return k->location_base + (l - DRIVER_SNAPSHOT_LOCATION_RELATIVE);
    }
    return l;
}

/* the location fields of an image (arrays at img[k], heap at img[DriverSnapshotArrayHeap], tags' f already coded) */
#define DRIVER_SNAPSHOT_LOCATIONS(img, c, FIX)                                 \
    do {                                                                       \
        cc::Sym *sy_ = (cc::Sym *)(img)[driver::DriverSnapshotArraySymbols];   \
        cc::Node *nd_ = (cc::Node *)(img)[driver::DriverSnapshotArrayNodes];   \
        cc::Tag *tg_ = (cc::Tag *)(img)[driver::DriverSnapshotArrayTags];      \
        Label *lb_ = (Label *)(img)[driver::DriverSnapshotArrayLabels];        \
        pp::DiagSpan *sp_ =                                                    \
            (pp::DiagSpan *)(img)[driver::DriverSnapshotArraySpans];           \
        cc::LazyToken *lt_ =                                                   \
            (cc::LazyToken *)(img)[driver::DriverSnapshotArrayLazyTypes];      \
        cc::LazyFunction *lf_ =                                                \
            (cc::LazyFunction                                                  \
                 *)(img)[driver::DriverSnapshotArrayLazyFunctions];            \
        for (uint32_t i_ = 0; i_ < (c)->nlzt; i_++)                            \
            lt_[i_].loc = FIX(lt_[i_].loc);                                    \
        for (uint32_t i_ = 0; i_ < (c)->nlzf; i_++) {                          \
            lf_[i_].loc = FIX(lf_[i_].loc);                                    \
            lf_[i_].plb = FIX(lf_[i_].plb);                                    \
            lf_[i_].ple = FIX(lf_[i_].ple);                                    \
            lf_[i_].z.base = FIX(lf_[i_].z.base);                              \
            lf_[i_].z.rloc = FIX(lf_[i_].z.rloc);                              \
        }                                                                      \
        for (uint32_t i_ = 0; i_ < (c)->nsym; i_++) {                          \
            sy_[i_].loc = FIX(sy_[i_].loc);                                    \
            sy_[i_].plb = FIX(sy_[i_].plb);                                    \
            sy_[i_].ple = FIX(sy_[i_].ple);                                    \
        }                                                                      \
        for (uint32_t i_ = 0; i_ < (c)->nnode; i_++) {                         \
            nd_[i_].loc = FIX(nd_[i_].loc);                                    \
            sp_[i_].b = FIX(sp_[i_].b);                                        \
            sp_[i_].e = FIX(sp_[i_].e);                                        \
        }                                                                      \
        for (uint32_t i_ = 0; i_ < (c)->nlabel; i_++)                          \
            lb_[i_].loc = FIX(lb_[i_].loc);                                    \
        for (uint32_t i_ = 0; i_ < (c)->types.ntag; i_++) {                    \
            tg_[i_].loc = FIX(tg_[i_].loc);                                    \
            if (tg_[i_].f) {                                                   \
                cc::Field *f_ =                                                \
                    (cc::Field *)((img)[driver::DriverSnapshotArrayHeap] +     \
                                  ((uintptr_t)tg_[i_].f - 1));                 \
                for (uint32_t j_ = 0; j_ < tg_[i_].nfield; j_++)               \
                    f_[j_].loc = FIX(f_[j_].loc);                              \
            }                                                                  \
        }                                                                      \
    } while (0)

/* the pointer fields of the arrays (in place) */
static void snapshot_pointers_translate(driver::SnapshotCoder *k, char **img,
                                        const cc::Context *c, bool enc)
{
    auto *tg =
        reinterpret_cast<cc::Tag *>(img[driver::DriverSnapshotArrayTags]);
    Cstr *st =
        reinterpret_cast<Cstr *>(img[driver::DriverSnapshotArrayStrings]);
    auto *as = reinterpret_cast<AstAsmStatement *>(
        img[driver::DriverSnapshotArrayAsmStatements]);

#define P(x)                                                                   \
    ((x) = (std::remove_reference_t<                                           \
            decltype(x)>)(enc ? driver::snapshot_pointer_encode(k, (x))        \
                              : driver::snapshot_pointer_decode(k, (x))))
    for (uint32_t i = 0; i < c->types.ntag; i++)
        P(tg[i].f);
    for (uint32_t i = 0; i < c->nstr; i++)
        P(st[i].s);
    for (uint32_t i = 0; i < c->nasm; i++) {
        P(as[i].ops);
        P(as[i].clob);
        P(as[i].labels);
    }
#undef P
}

/* the scalar state's heap pointers (in place) */
static void snapshot_state_translate(driver::SnapshotCoder *k, cc::Context *s,
                                     bool enc)
{
#define P(x)                                                                   \
    ((x) = (std::remove_reference_t<                                           \
            decltype(x)>)(enc ? driver::snapshot_pointer_encode(k, (x))        \
                              : driver::snapshot_pointer_decode(k, (x))))
    P(s->ptag);
    cc::HeapTableAllocator heap{nullptr};
    if (!enc)
        heap.context = s;
    auto translated = [&]<typename Slot>(Slot *slots) {
        P(slots);
        return slots;
    };
    s->type_index.relocate(translated, heap);
    s->function_type_index.relocate(
        translated,
        heap); /* (dops: the TU keeps its own, see driver_snapshot_restore) */
    for (uint32_t i = 0; i < CC_DIRECTORY_COUNT; i++) {
        P(s->odir[i]);
        P(s->tdir[i]);
        P(s->ldir[i]);
    }
#undef P
    s->switch_cases = nullptr;
}

/* ---------------- snapshots ---------------- */

static bool snapshot_memory_reserve(size_t n)
{
    uint64_t m = std::atomic_fetch_add_explicit(&driver::snapshot_memory_used,
                                                n, std::memory_order_relaxed);

    return m + n <= std::atomic_load_explicit(&driver::snapshot_memory_limit,
                                              std::memory_order_relaxed);
}

static void *snapshot_allocate(size_t n)
{
    void *p = malloc(n);

    if (!p) {
        common::out_of_memory();
    }
    return p;
}

static const driver::Snapshot *
snapshot_ancestor_find(const driver::SnapshotNode *n)
{
    for (n = n->parent; n; n = n->parent) {
        const driver::Snapshot *s =
            std::atomic_load_explicit(&n->snapshot, std::memory_order_acquire);

        if (s)
            return s;
    }
    return nullptr;
}

static thread_local char *snapshot_image_buffer;
static thread_local size_t snapshot_image_capacity;

static driver::Snapshot *snapshot_take(const cc::Context *c,
                                       const driver::SnapshotNode *n,
                                       uint32_t base)
{
    const driver::Snapshot *par = driver::snapshot_ancestor_find(n);
    size_t sz[driver::DriverSnapshotArrayCount],
        tot = 0, off[driver::DriverSnapshotArrayCount];
    std::array<char *, driver::DriverSnapshotArrayCount> img;
    driver::SnapshotCoder k = {.heap = c->heap,
                               .heap_size =
                                   static_cast<size_t>(c->hp - c->heap),
                               .target_heap = nullptr,
                               .location_base = base,
                               .failed = false};
    driver::Snapshot *s = nullptr;

    for (int a = 0; a < driver::DriverSnapshotArrayCount; a++) {
        driver::snapshot_array_base(c, a, &sz[a]);
        off[a] = tot;
        tot += (sz[a] + 15) & ~static_cast<size_t>(15);
    }
    if (tot > driver::snapshot_image_capacity) {
        if (driver::snapshot_image_buffer)
            port::memory_unmap(driver::snapshot_image_buffer,
                               driver::snapshot_image_capacity);
        driver::snapshot_image_capacity =
            (tot + (static_cast<size_t>(1) << 24)) &
            ~((static_cast<size_t>(1) << 24) - 1);
        driver::snapshot_image_buffer = static_cast<char *>(
            port::memory_map(driver::snapshot_image_capacity));
        if (driver::snapshot_image_buffer == nullptr) {
            driver::snapshot_image_buffer = nullptr,
            driver::snapshot_image_capacity = 0;
            return nullptr;
        }
    }
    for (int a = 0; a < driver::DriverSnapshotArrayCount; a++) {
        size_t m = 0;

        img[static_cast<size_t>(a)] =
            driver::snapshot_image_buffer + off[static_cast<size_t>(a)];
        memcpy(img[static_cast<size_t>(a)],
               driver::snapshot_array_base(c, a, &m),
               sz[static_cast<size_t>(a)]);
    }
    driver::snapshot_pointers_translate(&k, img.data(), c, true);
#define ENC(l) driver::snapshot_location_encode(&k, (l))
    DRIVER_SNAPSHOT_LOCATIONS(img, c, ENC);
#undef ENC
    if (k.failed)
        return nullptr;
    s = static_cast<driver::Snapshot *>(driver::snapshot_allocate(sizeof(*s)));
    s->state = *c;
    driver::snapshot_state_translate(&k, &s->state, true);
    s->state.prevloc = driver::snapshot_location_encode(&k, c->prevloc);
    if (k.failed) {
        free(s);
        return nullptr;
    }
    {
        size_t own = sizeof(*s);

        for (int a = 0; a < driver::DriverSnapshotArrayCount; a++) {
            size_t np = (sz[a] + DRIVER_SNAPSHOT_PAGE_SIZE - 1) /
                        DRIVER_SNAPSHOT_PAGE_SIZE;

            s->arrays[static_cast<size_t>(a)].bytes =
                sz[static_cast<size_t>(a)];
            s->arrays[static_cast<size_t>(a)].pages =
                static_cast<const char **>(
                    driver::snapshot_allocate((np ? np : 1) * sizeof(char *)));
            own += np * sizeof(char *);
            for (size_t i = 0; i < np; i++) {
                size_t len = sz[a] - i * DRIVER_SNAPSHOT_PAGE_SIZE <
                                     DRIVER_SNAPSHOT_PAGE_SIZE
                                 ? sz[a] - i * DRIVER_SNAPSHOT_PAGE_SIZE
                                 : DRIVER_SNAPSHOT_PAGE_SIZE;
                const char *src =
                    img[static_cast<size_t>(a)] + i * DRIVER_SNAPSHOT_PAGE_SIZE;
                char *pg = nullptr;

                if (par &&
                    i * DRIVER_SNAPSHOT_PAGE_SIZE + len <=
                        par->arrays[static_cast<size_t>(a)].bytes &&
                    !memcmp(par->arrays[static_cast<size_t>(a)].pages[i], src,
                            len)) {
                    s->arrays[static_cast<size_t>(a)].pages[i] =
                        par->arrays[static_cast<size_t>(a)].pages[i];
                    continue;
                }
                pg = static_cast<char *>(
                    driver::snapshot_allocate(DRIVER_SNAPSHOT_PAGE_SIZE));
                memcpy(pg, src, len);
                s->arrays[static_cast<size_t>(a)].pages[i] = pg;
                own += DRIVER_SNAPSHOT_PAGE_SIZE;
            }
        }
        if (!driver::snapshot_memory_reserve(own))
            return s; /* (published anyway: the cap stops the next ones) */
    }
    return s;
}

static void snapshot_restore(cc::Context *c, const driver::Snapshot *s,
                             uint32_t base)
{
    cc::Context keep = *c;
    driver::SnapshotCoder k = {.heap = nullptr,
                               .heap_size = 0,
                               .target_heap = c->heap,
                               .location_base = base,
                               .failed = false};
    std::array<char *, driver::DriverSnapshotArrayCount> img;

    /* ASan: the heap past this TU's first allocations is poisoned */
    common::asan_unpoison(c->heap,
                          s->arrays[driver::DriverSnapshotArrayHeap].bytes);
    for (int a = 0; a < driver::DriverSnapshotArrayCount; a++) {
        size_t n = 0;
        char *to = nullptr;
        if (a == driver::DriverSnapshotArrayHeap) {
            to = c->heap;
        } else {
            to = driver::snapshot_array_base(c, a, &n);
        }

        for (size_t i = 0; i * DRIVER_SNAPSHOT_PAGE_SIZE <
                           s->arrays[static_cast<size_t>(a)].bytes;
             i++) {
            size_t len = s->arrays[static_cast<size_t>(a)].bytes -
                                     i * DRIVER_SNAPSHOT_PAGE_SIZE <
                                 DRIVER_SNAPSHOT_PAGE_SIZE
                             ? s->arrays[static_cast<size_t>(a)].bytes -
                                   i * DRIVER_SNAPSHOT_PAGE_SIZE
                             : DRIVER_SNAPSHOT_PAGE_SIZE;

            memcpy(to + i * DRIVER_SNAPSHOT_PAGE_SIZE,
                   s->arrays[static_cast<size_t>(a)].pages[i], len);
        }
        img[static_cast<size_t>(a)] = to;
    }
    memcpy(c, &s->state, sizeof(*c));
    /* this TU's own: the token state, the arrays, options */
    c->p = keep.p;
    c->o = keep.o;
    memcpy(c->bail, keep.bail, sizeof(c->bail));
    c->rec =
        keep.rec; /* (the snapshot's points into the recording TU's stack, maybe another thread's) */
    memcpy(c->tk, keep.tk, sizeof(c->tk));
    c->ntk = keep.ntk;
    c->types.ty = keep.types.ty, c->types.params = keep.types.params,
    c->types.tags = keep.types.tags, c->syms = keep.syms;
    c->nodes = keep.nodes, c->lists = keep.lists, c->ipool = keep.ipool,
    c->fpool = keep.fpool;
    c->strs = keep.strs, c->labels = keep.labels, c->attr = keep.attr,
    c->asms = keep.asms;
    c->sstack = keep.sstack, c->toplevel = keep.toplevel, c->tlasm = keep.tlasm;
    c->span = keep.span, c->paren = keep.paren;
    c->lzt = keep.lzt, c->lzf = keep.lzf, c->lzs = keep.lzs;
    /* malloc'd and per TU: the snapshot's would be shared (and realloc'ed) by every TU restoring it */
    c->cases = keep.cases, c->ncase = keep.ncase, c->capcase = keep.capcase,
    c->case_base = keep.case_base;
    c->heap = keep.heap, c->hend = keep.hend, c->ptrc = keep.ptrc;
    c->hp = c->heap + s->arrays[driver::DriverSnapshotArrayHeap].bytes;
#if VCC_ASAN
    /* (the snapshot's own heap_poisoned came with the state) */
    if ((size_t)(c->hend - c->hp) > VASAN_WINDOW)
        c->heap_poisoned = c->hp + VASAN_WINDOW;
    else
        c->heap_poisoned = c->hend;
    common::asan_poison(c->hp, (size_t)(c->heap_poisoned - c->hp));
#endif
    c->dc = keep.dc;
    c->drb = keep.drb, c->ndrb = keep.ndrb,
    c->cdrb = keep.cdrb; /* (VCC_DRCOV: this TU's) */
    c->dr = keep.dr, c->dr_on = keep.dr_on;
    /* (a list in the recording TU's heap, not translated: -Wpsabi reports a
       prefix definition's result at its name) */
    c->psabi_sites = keep.psabi_sites;
    const cc::HeapTableAllocator heap{c};
    c->psabi_calls = decltype(c->psabi_calls)(heap);
    c->psabi_calls_seen = nullptr;
    c->dops = keep.dops,
    c->ndops = keep.ndops; /* (scratch in this TU's heap) */
    c->next_n = 0,
    c->ext_off = -1; /* (ext_on's caches: the snapshot TU's options and pp) */
    driver::snapshot_state_translate(&k, c, false);
    c->prevloc = driver::snapshot_location_decode(&k, s->state.prevloc);
#define DEC(l) driver::snapshot_location_decode(&k, (l))
    DRIVER_SNAPSHOT_LOCATIONS(img, c,
                              DEC); /* (first: the tags' f is still coded) */
#undef DEC
    driver::snapshot_pointers_translate(&k, img.data(), c, false);
    cc::replay_restored(c);
}

/* ---------------- the trie ---------------- */

/* every option before outfd can change what a header parses to (cc.h), so all
   of them key the trie, plus emit (code generation keeps more per decl) */
static uint64_t snapshot_options_signature(const cc::Options *o)
{
    const auto *p = reinterpret_cast<const unsigned char *>(o);
    uint64_t h = 1469598103934665603ull;

    for (size_t i = 0; i < offsetof(cc::Options, outfd); i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return (h ^ static_cast<uint64_t>(o->emit)) * 1099511628211ull;
}

static driver::SnapshotNode *snapshot_root_get(uint64_t sig)
{
    driver::SnapshotRoot *r = nullptr, *h = nullptr;

    for (;;) {
        h = std::atomic_load_explicit(&driver::snapshot_roots,
                                      std::memory_order_acquire);
        for (r = h; r; r = r->next)
            if (r->signature == sig)
                return &r->node;
        r = static_cast<driver::SnapshotRoot *>(calloc(1, sizeof(*r)));
        r->signature = sig;
        r->next = h;
        if (std::atomic_compare_exchange_strong_explicit(
                &driver::snapshot_roots, &h, r, std::memory_order_acq_rel,
                std::memory_order_acquire))
            return &r->node;
        free(r);
    }
}

static driver::SnapshotNode *snapshot_node_child(driver::SnapshotNode *n,
                                                 const void *e, unsigned ctr,
                                                 bool make)
{
    driver::SnapshotNode *h = nullptr, *x = nullptr;

    for (;;) {
        h = std::atomic_load_explicit(&n->children, std::memory_order_acquire);
        for (x = h; x; x = x->sibling)
            if (x->element == e && x->counter == ctr)
                return x;
        if (!make)
            return nullptr;
        x = static_cast<driver::SnapshotNode *>(calloc(1, sizeof(*x)));
        x->element = e;
        x->counter = ctr;
        x->parent = n;
        x->sibling = h;
        if (std::atomic_compare_exchange_strong_explicit(
                &n->children, &h, x, std::memory_order_acq_rel,
                std::memory_order_acquire))
            return x;
        free(x);
    }
}

/* ---------------- per TU ---------------- */

static void snapshot_environment_read()
{
    const char *m = getenv("VCC_DC_MAX_MB");

    std::atomic_store(&driver::snapshot_memory_limit,
                      static_cast<uint64_t>(m ? atoll(m) : 256) << 20);
    driver::snapshot_disabled = getenv("VCC_NODC") != nullptr;
}

void declaration_cache_begin(cc::Context *c)
{
    static port::Once once = PORT_ONCE_INIT;

    port::once(
        &once,
        driver::
            snapshot_environment_read); /* worker threads race to the first TU */
    c->dc = nullptr;
    if (driver::snapshot_disabled)
        return;
    c->dc = static_cast<driver::DeclarationCacheState *>(
        calloc(1, sizeof(driver::DeclarationCacheState)));
    c->dc->node =
        driver::snapshot_root_get(driver::snapshot_options_signature(c->o));
}

void declaration_cache_end(cc::Context *c)
{
    if (c->dc)
        std::atomic_fetch_add_explicit(&driver::snapshot_tokens_skipped,
                                       pp::skipped_token_count(c->p),
                                       std::memory_order_relaxed);
    free(c->dc);
    c->dc = nullptr;
}

void declaration_cache_materialize(cc::Context *c)
{
    driver::DeclarationCacheState *d = c->dc;
    const driver::Snapshot *s = std::atomic_load_explicit(
        &d->target->snapshot, std::memory_order_acquire);

    d->stale = false;
    driver::snapshot_restore(c, s, d->location_base);
    std::atomic_fetch_add_explicit(&driver::snapshot_restore_count, 1,
                                   std::memory_order_relaxed);
}

static void snapshot_mark_dead(cc::Context *c)
{
    if (c->dc->stale)
        driver::declaration_cache_materialize(c);
    c->dc->dead = true;
}

/* no snapshot from here on: state the snapshots do not hold (#pragma weak) */
void declaration_cache_kill(cc::Context *c)
{
    if (c->dc && !c->dc->dead)
        driver::snapshot_mark_dead(c);
}

void declaration_cache_boundary_slow(cc::Context *c)
{
    driver::DeclarationCacheState *d = c->dc;

    for (;;) {
        uint32_t n = 0;
        const pp::Topev *ev = pp::top_events(c->p, &n);
        uint64_t n_value = pp::token_count(c->p);

        if (!ev || c->ntk != 1) {
            driver::snapshot_mark_dead(c);
            return;
        }
        for (; d->events < n; d->events++) {
            const pp::Topev *topev = &ev[d->events];

            if (!topev->end) {
                if (d->is_open || topev->pos != d->position) {
                    driver::snapshot_mark_dead(c);
                    return;
                }
                if (!d->node->parent)
                    d->location_base = topev->base;
                d->open_event = *topev;
                d->is_open = true;
                continue;
            }
            /* a region ended: right before tk[0], or the chain is over */
            if (!d->is_open || !topev->e || topev->pos + 1 != n_value) {
                driver::snapshot_mark_dead(c);
                return;
            }
            d->is_open = false;
            d->position = topev->pos;
            d->node = driver::snapshot_node_child(d->node, topev->e,
                                                  d->open_event.ctr, true);
            std::atomic_fetch_add_explicit(&d->node->visits, 1,
                                           std::memory_order_relaxed);
            if (!d->stale && !c->dr_on &&
                std::atomic_load_explicit(&d->node->visits,
                                          std::memory_order_relaxed) >= 2 &&
                !std::atomic_load_explicit(&d->node->snapshot,
                                           std::memory_order_acquire) &&
                !c->errors && !c->ndiag && !pp::error_count(c->p) &&
                std::atomic_load_explicit(&driver::snapshot_memory_used,
                                          std::memory_order_relaxed) <
                    std::atomic_load_explicit(&driver::snapshot_memory_limit,
                                              std::memory_order_relaxed)) {
                driver::Snapshot *s = driver::snapshot_take(c, d->node,
                                                            d->location_base),
                                 *z = nullptr;

                if (s &&
                    std::atomic_compare_exchange_strong_explicit(
                        &d->node->snapshot, &z, s, std::memory_order_release,
                        std::memory_order_relaxed))
                    std::atomic_fetch_add_explicit(&driver::snapshot_take_count,
                                                   1,
                                                   std::memory_order_relaxed);
            }
        }
        /* tk[0] is the first token of a replayed region whose state is known: skip it */
        if (d->is_open && d->open_event.hit &&
            d->open_event.pos + 1 == n_value) {
            driver::SnapshotNode *x = driver::snapshot_node_child(
                d->node, d->open_event.e, d->open_event.ctr, false);

            if (x &&
                std::atomic_load_explicit(&x->snapshot,
                                          std::memory_order_acquire) &&
                pp::top_region_skip(c->p)) {
                d->stale = true;
                d->target = x;
                std::atomic_fetch_add_explicit(&driver::snapshot_region_count,
                                               1, std::memory_order_relaxed);
                cc::token_fetch_out_of_line(
                    c, &c->tk[0]); /* (a pragma restores first) */
                continue;
            }
        }
        if (d->stale)
            driver::declaration_cache_materialize(c);
        return;
    }
}

void declaration_cache_statistics_format(char *buf, size_t n)
{
    snprintf(
        buf, n,
        "decl cache: %lu restores, %lu regions (%.1f M tokens) skipped, "
        "%lu snapshots, %.1f MB",
        std::atomic_load(&driver::snapshot_restore_count),
        std::atomic_load(&driver::snapshot_region_count),
        static_cast<double>(
            std::atomic_load(&driver::snapshot_tokens_skipped)) /
            1e6,
        std::atomic_load(&driver::snapshot_take_count),
        static_cast<double>(std::atomic_load(&driver::snapshot_memory_used)) /
            (1 << 20));
}

} // namespace driver
