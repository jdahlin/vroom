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
module;

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <type_traits>
#include "common/asan.h"
#include "port/sync.h"

module cc;

import :internal;

extern "C++" {

#define CC_SNAPSHOT_PAGE_SIZE ((size_t)16384)
#define CC_SNAPSHOT_LOCATION_RELATIVE                                          \
    (1u                                                                        \
     << 31) /* encoded locations: CC_SNAPSHOT_LOCATION_RELATIVE + (loc - base) */

namespace cc
{

enum {
    SnapshotArrayTypes,
    SnapshotArrayParameters,
    SnapshotArrayTags,
    SnapshotArraySymbols,
    SnapshotArrayNodes,
    SnapshotArrayLists,
    SnapshotArrayIntegerPool,
    SnapshotArrayFloatPool,
    SnapshotArrayStrings,
    SnapshotArrayLabels,
    SnapshotArrayAttributes,
    SnapshotArrayAsmStatements,
    SnapshotArrayScopeStack,
    SnapshotArrayTopLevel,
    SnapshotArrayTopLevelAsm,
    SnapshotArraySpans,
    SnapshotArrayLazyTypes,
    SnapshotArrayLazyFunctions,
    SnapshotArrayLazySymbols,
    SnapshotArrayParentheses,
    SnapshotArrayHeap,
    SnapshotArrayCount
};

struct SnapshotArray {
    size_t bytes;       /* bytes */
    const char **pages; /* ceil(n / CC_SNAPSHOT_PAGE_SIZE) pages */
};

struct Snapshot {
    Context state; /* the scalar state; pointers into the heap as offsets */
    std::array<SnapshotArray, SnapshotArrayCount> arrays{};
};

struct SnapshotNode {
    const void *element;
    unsigned counter;
    std::atomic<SnapshotNode *> children;
    SnapshotNode *sibling;
    SnapshotNode *parent;
    std::atomic<uint32_t> visits;
    std::atomic<Snapshot *> snapshot;
};

struct SnapshotRoot;
struct SnapshotRoot {
    uint64_t signature;
    SnapshotNode node;
    SnapshotRoot *next;
};
static std::atomic<SnapshotRoot *> snapshot_roots;

static std::atomic<uint64_t> snapshot_memory_used, snapshot_memory_limit;
static std::atomic<unsigned long> snapshot_take_count, snapshot_restore_count,
    snapshot_region_count;
static int snapshot_disabled;
static std::atomic<uint64_t> snapshot_tokens_skipped;

/* ---------------- the arrays of a cc ---------------- */

static void *snapshot_array_base(const Context *c, int k, size_t *n)
{
    switch (k) {
    case SnapshotArrayTypes:
        *n = c->types.nty * sizeof(Ctype);
        return c->types.ty;
    case SnapshotArrayParameters:
        *n = c->types.nparams * sizeof(AstQualifiedType);
        return c->types.params;
    case SnapshotArrayTags:
        *n = c->types.ntag * sizeof(Tag);
        return c->types.tags;
    case SnapshotArraySymbols:
        *n = c->nsym * sizeof(Sym);
        return c->syms;
    case SnapshotArrayNodes:
        *n = c->nnode * sizeof(Node);
        return c->nodes;
    case SnapshotArrayLists:
        *n = c->nlist * sizeof(uint32_t);
        return c->lists;
    case SnapshotArrayIntegerPool:
        *n = c->nipool * sizeof(I128);
        return c->ipool;
    case SnapshotArrayFloatPool:
        *n = c->nfpool * sizeof(double);
        return c->fpool;
    case SnapshotArrayStrings:
        *n = c->nstr * sizeof(Cstr);
        return c->strs;
    case SnapshotArrayLabels:
        *n = c->nlabel * sizeof(Label);
        return c->labels;
    case SnapshotArrayAttributes:
        *n = c->nattr * sizeof(Attrs);
        return c->attr;
    case SnapshotArrayAsmStatements:
        *n = c->nasm * sizeof(AstAsmStatement);
        return c->asms;
    case SnapshotArrayScopeStack:
        *n = c->nsstack * sizeof(uint32_t);
        return c->sstack;
    case SnapshotArrayTopLevel:
        *n = c->ntoplevel * sizeof(uint32_t);
        return c->toplevel;
    case SnapshotArrayTopLevelAsm:
        *n = c->ntlasm * sizeof(uint32_t);
        return c->tlasm;
    case SnapshotArraySpans:
        *n = c->nnode * sizeof(diag::Span);
        return c->span;
    case SnapshotArrayLazyTypes:
        *n = c->nlzt * sizeof(LazyToken);
        return c->lzt;
    case SnapshotArrayLazyFunctions:
        *n = c->nlzf * sizeof(LazyFunction);
        return c->lzf;
    case SnapshotArrayLazySymbols:
        *n = c->nlzs;
        return c->lzs;
    case SnapshotArrayParentheses:
        *n = c->nnode * sizeof(*c->paren);
        return c->paren;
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

static void *snapshot_pointer_encode(SnapshotCoder *k, const void *p)
{
    if (!p)
        return nullptr;
    if (static_cast<const char *>(p) < k->heap ||
        static_cast<const char *>(p) >= k->heap + k->heap_size) {
        k->failed = true;
        return nullptr;
    }
    return heap_offset_pointer<void>(
        static_cast<uintptr_t>(static_cast<const char *>(p) - k->heap) + 1);
}

static void *snapshot_pointer_decode(const SnapshotCoder *k, const void *p)
{
    if (p) {
        return k->target_heap + (heap_offset_value(p) - 1);
    }
    return nullptr;
}

static inline uint32_t snapshot_location_encode(SnapshotCoder *k, uint32_t l)
{
    if (l < k->location_base)
        return l;
    if (l - k->location_base >= CC_SNAPSHOT_LOCATION_RELATIVE)
        k->failed = true;
    return CC_SNAPSHOT_LOCATION_RELATIVE + (l - k->location_base);
}

static inline uint32_t snapshot_location_decode(const SnapshotCoder *k,
                                                uint32_t l)
{
    if (l >= CC_SNAPSHOT_LOCATION_RELATIVE) {
        return k->location_base + (l - CC_SNAPSHOT_LOCATION_RELATIVE);
    }
    return l;
}

/* a pointer into the heap, in place */
template <typename T>
static void snapshot_pointer_translate(SnapshotCoder *k, T *&p, bool encodes)
{
    p = static_cast<T *>(encodes ? snapshot_pointer_encode(k, p)
                                 : snapshot_pointer_decode(k, p));
}

static void snapshot_location_translate(SnapshotCoder *k, uint32_t &l,
                                        bool encodes)
{
    l = encodes ? snapshot_location_encode(k, l)
                : snapshot_location_decode(k, l);
}

/* the arrays of a unit, or their copies */
using SnapshotImage = std::array<void *, SnapshotArrayCount>;

template <typename T, typename Count>
static auto image_range(const SnapshotImage &image, int array, Count count)
{
    return common::vspan(static_cast<T *>(image[static_cast<size_t>(array)]),
                         count);
}

/* the location fields of an image (the tags' f already coded) */
static void snapshot_locations_translate(SnapshotCoder *k,
                                         const SnapshotImage &image,
                                         const Context *c, bool encodes)
{
    for (auto &token :
         image_range<LazyToken>(image, SnapshotArrayLazyTypes, c->nlzt))
        snapshot_location_translate(k, token.loc, encodes);
    for (auto &function : image_range<LazyFunction>(
             image, SnapshotArrayLazyFunctions, c->nlzf)) {
        snapshot_location_translate(k, function.loc, encodes);
        snapshot_location_translate(k, function.plb, encodes);
        snapshot_location_translate(k, function.ple, encodes);
        snapshot_location_translate(k, function.z.base, encodes);
        snapshot_location_translate(k, function.z.rloc, encodes);
    }
    for (auto &symbol :
         image_range<Sym>(image, SnapshotArraySymbols, c->nsym)) {
        snapshot_location_translate(k, symbol.loc, encodes);
        snapshot_location_translate(k, symbol.plb, encodes);
        snapshot_location_translate(k, symbol.ple, encodes);
    }
    for (auto &node : image_range<Node>(image, SnapshotArrayNodes, c->nnode))
        snapshot_location_translate(k, node.loc, encodes);
    for (auto &span :
         image_range<diag::Span>(image, SnapshotArraySpans, c->nnode)) {
        snapshot_location_translate(k, span.b, encodes);
        snapshot_location_translate(k, span.e, encodes);
    }
    for (auto &label :
         image_range<Label>(image, SnapshotArrayLabels, c->nlabel))
        snapshot_location_translate(k, label.loc, encodes);
    char *heap = static_cast<char *>(image[SnapshotArrayHeap]);
    for (auto &tag :
         image_range<Tag>(image, SnapshotArrayTags, c->types.ntag)) {
        snapshot_location_translate(k, tag.loc, encodes);
        if (!tag.f)
            continue;
        auto *fields = heap_object<Field>(heap + heap_offset_value(tag.f) - 1);
        for (auto &field : common::vspan(fields, tag.nfield))
            snapshot_location_translate(k, field.loc, encodes);
    }
}

/* the pointer fields of the arrays (in place) */
static void snapshot_pointers_translate(SnapshotCoder *k,
                                        const SnapshotImage &image,
                                        const Context *c, bool encodes)
{
    for (auto &tag : image_range<Tag>(image, SnapshotArrayTags, c->types.ntag))
        snapshot_pointer_translate(k, tag.f, encodes);
    for (auto &string : image_range<Cstr>(image, SnapshotArrayStrings, c->nstr))
        snapshot_pointer_translate(k, string.s, encodes);
    for (auto &statement : image_range<AstAsmStatement>(
             image, SnapshotArrayAsmStatements, c->nasm)) {
        snapshot_pointer_translate(k, statement.ops, encodes);
        snapshot_pointer_translate(k, statement.clob, encodes);
        snapshot_pointer_translate(k, statement.labels, encodes);
    }
}

/* the scalar state's heap pointers (in place) */
static void snapshot_state_translate(SnapshotCoder *k, Context *s, bool enc)
{
    HeapTableAllocator heap{nullptr};
    if (!enc)
        heap.context = s;
    auto translated = [&]<typename Slot>(Slot *slots) {
        snapshot_pointer_translate(k, slots, enc);
        return slots;
    };
    s->type_index.relocate(translated, heap);
    s->function_type_index.relocate(
        translated,
        heap); /* (dops: the TU keeps its own, see driver_snapshot_restore) */
    for (uint32_t i = 0; i < CC_DIRECTORY_COUNT; i++) {
        snapshot_pointer_translate(k, s->odir[i], enc);
        snapshot_pointer_translate(k, s->tdir[i], enc);
        snapshot_pointer_translate(k, s->ldir[i], enc);
    }
    s->switch_cases = nullptr;
}

/* ---------------- snapshots ---------------- */

static bool snapshot_memory_reserve(size_t n)
{
    uint64_t m = std::atomic_fetch_add_explicit(&snapshot_memory_used, n,
                                                std::memory_order_relaxed);

    return m + n <= std::atomic_load_explicit(&snapshot_memory_limit,
                                              std::memory_order_relaxed);
}

static void *snapshot_allocate(size_t n)
{
    return common::HeapAllocator::allocate(n);
}

static const Snapshot *snapshot_ancestor_find(const SnapshotNode *n)
{
    for (n = n->parent; n; n = n->parent) {
        const Snapshot *s =
            std::atomic_load_explicit(&n->snapshot, std::memory_order_acquire);

        if (s)
            return s;
    }
    return nullptr;
}

static thread_local char *snapshot_image_buffer;
static thread_local size_t snapshot_image_capacity;

static Snapshot *snapshot_take(const Context *c, const SnapshotNode *n,
                               uint32_t base)
{
    const Snapshot *par = snapshot_ancestor_find(n);
    size_t sz[SnapshotArrayCount], tot = 0, off[SnapshotArrayCount];
    SnapshotImage img{};
    SnapshotCoder k = {.heap = c->heap,
                       .heap_size = static_cast<size_t>(c->hp - c->heap),
                       .target_heap = nullptr,
                       .location_base = base,
                       .failed = false};
    Snapshot *s = nullptr;

    for (int a = 0; a < SnapshotArrayCount; a++) {
        snapshot_array_base(c, a, &sz[a]);
        off[a] = tot;
        tot += (sz[a] + 15) & ~static_cast<size_t>(15);
    }
    if (tot > snapshot_image_capacity) {
        if (snapshot_image_buffer)
            port::memory_unmap(snapshot_image_buffer, snapshot_image_capacity);
        snapshot_image_capacity = (tot + (static_cast<size_t>(1) << 24)) &
                                  ~((static_cast<size_t>(1) << 24) - 1);
        snapshot_image_buffer =
            static_cast<char *>(port::memory_map(snapshot_image_capacity));
        if (snapshot_image_buffer == nullptr) {
            snapshot_image_buffer = nullptr, snapshot_image_capacity = 0;
            return nullptr;
        }
    }
    /* (ASan: the heap is copied whole, with what was released in it) */
    common::asan_unpoison(c->heap, sz[SnapshotArrayHeap]);
    for (int a = 0; a < SnapshotArrayCount; a++) {
        size_t m = 0;

        img[static_cast<size_t>(a)] =
            snapshot_image_buffer + off[static_cast<size_t>(a)];
        memcpy(img[static_cast<size_t>(a)], snapshot_array_base(c, a, &m),
               sz[static_cast<size_t>(a)]);
    }
    snapshot_pointers_translate(&k, img, c, true);
    snapshot_locations_translate(&k, img, c, true);
    if (k.failed)
        return nullptr;
    s = static_cast<Snapshot *>(snapshot_allocate(sizeof(*s)));
    s->state = *c;
    snapshot_state_translate(&k, &s->state, true);
    s->state.previous.loc = snapshot_location_encode(&k, c->previous.loc);
    if (k.failed) {
        common::HeapAllocator::release(s);
        return nullptr;
    }
    {
        size_t own = sizeof(*s);

        for (int a = 0; a < SnapshotArrayCount; a++) {
            size_t np =
                (sz[a] + CC_SNAPSHOT_PAGE_SIZE - 1) / CC_SNAPSHOT_PAGE_SIZE;

            s->arrays[static_cast<size_t>(a)].bytes =
                sz[static_cast<size_t>(a)];
            s->arrays[static_cast<size_t>(a)].pages =
                static_cast<const char **>(
                    snapshot_allocate((np ? np : 1) * sizeof(char *)));
            own += np * sizeof(char *);
            for (size_t i = 0; i < np; i++) {
                size_t len =
                    sz[a] - i * CC_SNAPSHOT_PAGE_SIZE < CC_SNAPSHOT_PAGE_SIZE
                        ? sz[a] - i * CC_SNAPSHOT_PAGE_SIZE
                        : CC_SNAPSHOT_PAGE_SIZE;
                const char *src =
                    static_cast<const char *>(img[static_cast<size_t>(a)]) +
                    i * CC_SNAPSHOT_PAGE_SIZE;
                char *pg = nullptr;

                if (par &&
                    i * CC_SNAPSHOT_PAGE_SIZE + len <=
                        par->arrays[static_cast<size_t>(a)].bytes &&
                    !memcmp(par->arrays[static_cast<size_t>(a)].pages[i], src,
                            len)) {
                    s->arrays[static_cast<size_t>(a)].pages[i] =
                        par->arrays[static_cast<size_t>(a)].pages[i];
                    continue;
                }
                pg = static_cast<char *>(
                    snapshot_allocate(CC_SNAPSHOT_PAGE_SIZE));
                memcpy(pg, src, len);
                s->arrays[static_cast<size_t>(a)].pages[i] = pg;
                own += CC_SNAPSHOT_PAGE_SIZE;
            }
        }
        if (!snapshot_memory_reserve(own))
            return s; /* (published anyway: the cap stops the next ones) */
    }
    return s;
}

static void snapshot_restore(Context *c, const Snapshot *s, uint32_t base)
{
    Context keep = *c;
    SnapshotCoder k = {.heap = nullptr,
                       .heap_size = 0,
                       .target_heap = c->heap,
                       .location_base = base,
                       .failed = false};
    SnapshotImage img{};

    /* ASan: the heap past this TU's first allocations is poisoned */
    common::asan_unpoison(c->heap, s->arrays[SnapshotArrayHeap].bytes);
    for (int a = 0; a < SnapshotArrayCount; a++) {
        size_t n = 0;
        char *to = nullptr;
        if (a == SnapshotArrayHeap) {
            to = c->heap;
        } else {
            to = static_cast<char *>(snapshot_array_base(c, a, &n));
        }

        for (size_t i = 0; i * CC_SNAPSHOT_PAGE_SIZE <
                           s->arrays[static_cast<size_t>(a)].bytes;
             i++) {
            size_t len = s->arrays[static_cast<size_t>(a)].bytes -
                                     i * CC_SNAPSHOT_PAGE_SIZE <
                                 CC_SNAPSHOT_PAGE_SIZE
                             ? s->arrays[static_cast<size_t>(a)].bytes -
                                   i * CC_SNAPSHOT_PAGE_SIZE
                             : CC_SNAPSHOT_PAGE_SIZE;

            memcpy(to + i * CC_SNAPSHOT_PAGE_SIZE,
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
    c->cases = keep.cases, c->case_base = keep.case_base;
    c->heap = keep.heap, c->hend = keep.hend, c->ptrc = keep.ptrc;
    c->hp = c->heap + s->arrays[SnapshotArrayHeap].bytes;
#if VCC_ASAN
    /* (the snapshot's own heap_poisoned came with the state) */
    if ((size_t)(c->hend - c->hp) > VASAN_WINDOW)
        c->heap_poisoned = c->hp + VASAN_WINDOW;
    else
        c->heap_poisoned = c->hend;
    common::asan_poison(c->hp, (size_t)(c->heap_poisoned - c->hp));
#endif
    c->dc = keep.dc;
    c->tyb = keep.tyb; /* (the recording unit freed its own) */
    c->drb = keep.drb; /* (VCC_DRCOV: this TU's) */
    c->dr = keep.dr, c->dr_on = keep.dr_on;
    /* (a list in the recording TU's heap, not translated: -Wpsabi reports a
       prefix definition's result at its name) */
    c->psabi_sites = keep.psabi_sites;
    const HeapTableAllocator heap{c};
    c->psabi_calls = decltype(c->psabi_calls)(heap);
    c->prototype_tags = decltype(c->prototype_tags)(heap);
    c->psabi_calls_seen = nullptr;
    c->dops = keep.dops,
    c->ndops = keep.ndops; /* (scratch in this TU's heap) */
    c->next_n = 0,
    c->ext_off = -1; /* (ext_on's caches: the snapshot TU's options and pp) */
    snapshot_state_translate(&k, c, false);
    c->previous.loc = snapshot_location_decode(&k, s->state.previous.loc);
    snapshot_locations_translate(
        &k, img, c, false); /* (first: the tags' f is still coded) */
    snapshot_pointers_translate(&k, img, c, false);
    replay_restored(c);
}

/* ---------------- the trie ---------------- */

/* every option before outfd can change what a header parses to (cc.h), so all
   of them key the trie, plus emit (code generation keeps more per decl) */
static uint64_t snapshot_options_signature(const Options *o)
{
    return common::hash_combine(
        common::hash_fnv1a(static_cast<const ParseOptions *>(o),
                           sizeof(ParseOptions)),
        static_cast<uint64_t>(o->emit));
}

static SnapshotNode *snapshot_root_get(uint64_t sig)
{
    SnapshotRoot *r = nullptr, *h = nullptr;

    for (;;) {
        h = std::atomic_load_explicit(&snapshot_roots,
                                      std::memory_order_acquire);
        for (r = h; r; r = r->next)
            if (r->signature == sig)
                return &r->node;
        r = static_cast<SnapshotRoot *>(
            common::HeapAllocator::allocate_zeroed(sizeof(*r)));
        r->signature = sig;
        r->next = h;
        if (std::atomic_compare_exchange_strong_explicit(
                &snapshot_roots, &h, r, std::memory_order_acq_rel,
                std::memory_order_acquire))
            return &r->node;
        common::HeapAllocator::release(r);
    }
}

static SnapshotNode *snapshot_node_child(SnapshotNode *n, const void *e,
                                         unsigned ctr, bool make)
{
    SnapshotNode *h = nullptr, *x = nullptr;

    for (;;) {
        h = std::atomic_load_explicit(&n->children, std::memory_order_acquire);
        for (x = h; x; x = x->sibling)
            if (x->element == e && x->counter == ctr)
                return x;
        if (!make)
            return nullptr;
        x = static_cast<SnapshotNode *>(
            common::HeapAllocator::allocate_zeroed(sizeof(*x)));
        x->element = e;
        x->counter = ctr;
        x->parent = n;
        x->sibling = h;
        if (std::atomic_compare_exchange_strong_explicit(
                &n->children, &h, x, std::memory_order_acq_rel,
                std::memory_order_acquire))
            return x;
        common::HeapAllocator::release(x);
    }
}

/* ---------------- per TU ---------------- */

static void snapshot_environment_read()
{
    const char *m = getenv("VCC_DC_MAX_MB");

    std::atomic_store(&snapshot_memory_limit,
                      static_cast<uint64_t>(m ? atoll(m) : 256) << 20);
    snapshot_disabled = getenv("VCC_NODC") != nullptr;
}

void declaration_cache_begin(Context *c)
{
    static port::Once once = PORT_ONCE_INIT;

    port::once(
        &once,
        snapshot_environment_read); /* worker threads race to the first TU */
    if (snapshot_disabled) {
        c->dc = nullptr;
        return;
    }
    c->dc->node = snapshot_root_get(snapshot_options_signature(c->o));
}

void declaration_cache_end(Context *c)
{
    if (c->dc)
        std::atomic_fetch_add_explicit(&snapshot_tokens_skipped,
                                       pp::skipped_token_count(c->p),
                                       std::memory_order_relaxed);
    c->dc = nullptr;
}

void declaration_cache_materialize(Context *c)
{
    DeclarationCacheState *d = c->dc;
    const Snapshot *s = std::atomic_load_explicit(&d->target->snapshot,
                                                  std::memory_order_acquire);

    d->stale = false;
    snapshot_restore(c, s, d->location_base);
    std::atomic_fetch_add_explicit(&snapshot_restore_count, 1,
                                   std::memory_order_relaxed);
}

static void snapshot_mark_dead(Context *c)
{
    if (c->dc->stale)
        declaration_cache_materialize(c);
    c->dc->dead = true;
}

/* no snapshot from here on: state the snapshots do not hold (#pragma weak) */
void declaration_cache_kill(Context *c)
{
    if (c->dc && !c->dc->dead)
        snapshot_mark_dead(c);
}

void declaration_cache_boundary_slow(Context *c)
{
    DeclarationCacheState *d = c->dc;

    for (;;) {
        uint32_t n = 0;
        const pp::Topev *ev = pp::top_events(c->p, &n);
        uint64_t n_value = pp::token_count(c->p);

        if (!ev || c->ntk != 1) {
            snapshot_mark_dead(c);
            return;
        }
        for (; d->events < n; d->events++) {
            const pp::Topev *topev = &ev[d->events];

            if (!topev->end) {
                if (d->is_open || topev->pos != d->position) {
                    snapshot_mark_dead(c);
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
                snapshot_mark_dead(c);
                return;
            }
            d->is_open = false;
            d->position = topev->pos;
            d->node =
                snapshot_node_child(d->node, topev->e, d->open_event.ctr, true);
            std::atomic_fetch_add_explicit(&d->node->visits, 1,
                                           std::memory_order_relaxed);
            if (!d->stale && !c->dr_on &&
                std::atomic_load_explicit(&d->node->visits,
                                          std::memory_order_relaxed) >= 2 &&
                !std::atomic_load_explicit(&d->node->snapshot,
                                           std::memory_order_acquire) &&
                !c->errors && !c->ndiag && !pp::error_count(c->p) &&
                std::atomic_load_explicit(&snapshot_memory_used,
                                          std::memory_order_relaxed) <
                    std::atomic_load_explicit(&snapshot_memory_limit,
                                              std::memory_order_relaxed)) {
                Snapshot *s = snapshot_take(c, d->node, d->location_base),
                         *z = nullptr;

                if (s &&
                    std::atomic_compare_exchange_strong_explicit(
                        &d->node->snapshot, &z, s, std::memory_order_release,
                        std::memory_order_relaxed))
                    std::atomic_fetch_add_explicit(&snapshot_take_count, 1,
                                                   std::memory_order_relaxed);
            }
        }
        /* tk[0] is the first token of a replayed region whose state is known: skip it */
        if (d->is_open && d->open_event.hit &&
            d->open_event.pos + 1 == n_value) {
            SnapshotNode *x = snapshot_node_child(d->node, d->open_event.e,
                                                  d->open_event.ctr, false);

            if (x &&
                std::atomic_load_explicit(&x->snapshot,
                                          std::memory_order_acquire) &&
                pp::top_region_skip(c->p)) {
                d->stale = true;
                d->target = x;
                std::atomic_fetch_add_explicit(&snapshot_region_count, 1,
                                               std::memory_order_relaxed);
                token_fetch_out_of_line(
                    c, &c->tk[0]); /* (a pragma restores first) */
                continue;
            }
        }
        if (d->stale)
            declaration_cache_materialize(c);
        return;
    }
}

void declaration_cache_statistics_format(char *buf, size_t n)
{
    snprintf(buf, n,
             "decl cache: %lu restores, %lu regions (%.1f M tokens) skipped, "
             "%lu snapshots, %.1f MB",
             std::atomic_load(&snapshot_restore_count),
             std::atomic_load(&snapshot_region_count),
             static_cast<double>(std::atomic_load(&snapshot_tokens_skipped)) /
                 1e6,
             std::atomic_load(&snapshot_take_count),
             static_cast<double>(std::atomic_load(&snapshot_memory_used)) /
                 (1 << 20));
}

} // namespace cc

} // extern "C++"
