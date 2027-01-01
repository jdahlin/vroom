/*
 * The identifier table behind port/intern.h: an open-addressing table of
 * 64-bit slots (hash << 32 | id) shared by all threads, the entries
 * (spelling, length, hash, first 16 bytes) indexed by id, and the
 * registration of a language's preset names (its keywords).
 *
 * The table starts at 2^15 slots and doubles at half full, up to 2^24: a
 * hello world touches 256 KiB, not a 64 MiB table at random.  A lookup takes
 * no lock: it probes the table it loaded.  An insert takes a mutex, probes
 * the current table again, and grows it into a new one built from the
 * entries; an old table stays for the lookups still in it (a lookup there
 * can only miss, and a miss goes to the insert, which looks again).  The
 * old tables together are no larger than the current one.
 * The table and the entries are job regions (port/job-regions.h) that
 * outlive a job; the hash is CRC32C over 8-byte words (port/crc32c.h).
 */
#include <array>
#include "port/memory.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "port/crc32c.h"
#include <atomic>
#include "port/sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/intern.h"
#include "common/fail.h"
#include "port/job-regions.h"
#include "port/cpu.h"

constexpr auto SLOT_BITS_FIRST = 15;
constexpr auto SLOT_BITS_MAX = 24;
#define MAX_ENT ((1u << VINTERN_ID_BITS) / 4 * 3)

namespace port
{
static_assert(MAX_ENT <= (1u << VINTERN_ID_BITS),
              "ids must fit the id-indexed tables");

/* the low n (0..8) bytes */
static constexpr uint64_t low_bytes(int n)
{
    return n >= 8 ? ~uint64_t{0} : n <= 0 ? 0 : (uint64_t{1} << (8 * n)) - 1;
}
const std::array<std::array<uint64_t, 2>, 17> intern_wmask = {
    {{low_bytes(0), low_bytes(-8)},
     {low_bytes(1), low_bytes(-7)},
     {low_bytes(2), low_bytes(-6)},
     {low_bytes(3), low_bytes(-5)},
     {low_bytes(4), low_bytes(-4)},
     {low_bytes(5), low_bytes(-3)},
     {low_bytes(6), low_bytes(-2)},
     {low_bytes(7), low_bytes(-1)},
     {low_bytes(8), low_bytes(0)},
     {low_bytes(9), low_bytes(1)},
     {low_bytes(10), low_bytes(2)},
     {low_bytes(11), low_bytes(3)},
     {low_bytes(12), low_bytes(4)},
     {low_bytes(13), low_bytes(5)},
     {low_bytes(14), low_bytes(6)},
     {low_bytes(15), low_bytes(7)},
     {low_bytes(16), low_bytes(8)}}};

/* its entries lie behind it, in the same allocation */
struct alignas(uint64_t) InternTable {
    uint32_t bits;

    std::atomic<uint64_t> *slots()
    {
        return common::object_at<std::atomic<uint64_t>>(this + 1);
    }
};

static std::atomic<port::InternTable *> table;
static port::Mutex table_lock = PORT_MUTEX_INIT;
static uint32_t table_used; /* slots in use (table_lock) */
port::Vident *intern_ents;
static std::atomic<uint32_t> nent = 1; /* id 0 = none */

/* mapped where touched (port/reserve.h): the records and spellings are
   written front to back */
static void *reserve(size_t n)
{
    return port::vreserve(n, "vcc: mmap");
}

/* little-endian load of the first n (< 8) bytes of the word at s */
static inline uint64_t tail(const char *s, size_t n)
{
    uint64_t w = 0;

    memcpy(&w, s, 8);
    if (n) {
        return w & (~0ull >> (64 - 8 * n));
    }
    return 0;
}

uint32_t intern_hash(const char *s, size_t len)
{
    uint64_t w0 = 0, w1 = 0, w = 0;
    auto h = static_cast<uint32_t>(len);
    size_t i = 0;

    if (len <= 16) {
        /* as vintern_fast: always two words, zero padded */
        port::intern_words(s, len, &w0, &w1);
        return port::crc32c_pair(h, w0, w1) * 0x9E3779B1u;
    }
    for (i = 0; i + 8 <= len; i += 8) {
        memcpy(&w, s + i, 8);
        h = port::crc32cd(h, w);
    }
    if (i < len)
        h = port::crc32cd(h, tail(s + i, len - i));
    /* slot index uses the high bits: mix */
    return h * 0x9E3779B1u;
}

static inline int same(const char *a, const char *b, size_t len)
{
    uint64_t x = 0, y = 0;
    size_t i = 0;

    for (i = 0; i + 8 <= len; i += 8) {
        memcpy(&x, a + i, 8);
        memcpy(&y, b + i, 8);
        if (x != y)
            return 0;
    }
    return tail(a + i, len - i) == tail(b + i, len - i);
}

static VNORETURN VNOINLINE void intern_full()
{
    std::array<char, 96> m;

    snprintf(m.data(), sizeof(m),
             "identifier table full (more than %u distinct identifiers)",
             MAX_ENT);
    common::job_fail_table_full(m.data());
}

static port::InternTable *table_new(uint32_t bits)
{
    auto *t = static_cast<port::InternTable *>(
        calloc(1, sizeof(port::InternTable) +
                      (static_cast<size_t>(1) << bits) * sizeof(uint64_t)));

    if (!t)
        common::out_of_memory();
    t->bits = bits;
    return t;
}

static int entry_is(uint64_t v, uint32_t hash, const char *s, size_t len,
                    uint64_t w0, uint64_t w1)
{
    if (static_cast<uint32_t>(v >> 32) != hash)
        return 0;
    const port::Vident *e = &port::intern_ents[static_cast<uint32_t>(v)];
    return e->len == len && e->w0 == w0 && e->w1 == w1 &&
           (len <= 16 || same(e->s + 16, s + 16, len - 16));
}

/* the id of s in t, or 0 with *empty the slot where it would go */
static inline uint32_t probe(port::InternTable *t, const char *s, size_t len,
                             uint32_t hash, uint64_t w0, uint64_t w1,
                             uint32_t *empty)
{
    uint32_t mask = (1u << t->bits) - 1;

    for (uint32_t i = hash >> (32 - t->bits);; i = (i + 1) & mask) {
        uint64_t v = std::atomic_load_explicit(&t->slots()[i],
                                               std::memory_order_acquire);

        if (!v) {
            *empty = i;
            return 0;
        }
        if (entry_is(v, hash, s, len, w0, w1))
            return static_cast<uint32_t>(v);
    }
}

/* the table twice as large, from the entries (table_lock held) */
static void grow(port::InternTable *t)
{
    if (t->bits >= SLOT_BITS_MAX)
        return;
    port::InternTable *n = table_new(t->bits + 1);
    uint32_t mask = (1u << n->bits) - 1;
    uint32_t count =
        std::atomic_load_explicit(&nent, std::memory_order_relaxed);

    for (uint32_t id = 1; id < count; id++) {
        uint32_t hash = port::intern_ents[id].hash;
        uint32_t i = hash >> (32 - n->bits);
        while (std::atomic_load_explicit(&n->slots()[i],
                                         std::memory_order_relaxed))
            i = (i + 1) & mask;
        std::atomic_store_explicit(&n->slots()[i],
                                   static_cast<uint64_t>(hash) << 32 | id,
                                   std::memory_order_relaxed);
    }
    /* the old table is left to the lookups still probing it */
    std::atomic_store_explicit(&table, n, std::memory_order_release);
}

/* a miss: under the lock, looked up again and inserted */
static VNOINLINE uint32_t insert(const char *s, size_t len, uint32_t hash,
                                 uint64_t w0, uint64_t w1)
{
    uint32_t empty = 0, id = 0;

    port::mutex_lock(&table_lock);
    port::InternTable *t =
        std::atomic_load_explicit(&table, std::memory_order_relaxed);
    id = probe(t, s, len, hash, w0, w1, &empty);
    if (!id) {
        id = std::atomic_load_explicit(&nent, std::memory_order_relaxed);
        if (id >= MAX_ENT) {
            port::mutex_unlock(&table_lock);
            port::intern_full();
        }
        port::intern_ents[id] =
            VCC_LITERAL(port::Vident, s, (uint32_t)len, hash, w0, w1);
        std::atomic_store_explicit(&nent, id + 1, std::memory_order_release);
        std::atomic_store_explicit(&t->slots()[empty],
                                   static_cast<uint64_t>(hash) << 32 | id,
                                   std::memory_order_release);
        if (++table_used * 2 > (1u << t->bits))
            grow(t);
    }
    port::mutex_unlock(&table_lock);
    return id;
}

#ifdef VLEX_STATS
extern unsigned long vlex_stat[512];
static uint32_t vintern_(const char *s, size_t len, uint32_t hash);
uint32_t vintern(const char *s, size_t len, uint32_t hash)
{
    uint64_t t0 = port::cycle_counter();
    uint32_t r = vintern_(s, len, hash);

    vlex_stat[321] += port::cycle_counter() - t0;
    return r;
}
#define vintern vintern_
static
#endif
    /* a lookup loop without the lock (most identifiers exist already) */
    uint32_t vintern(const char *s, size_t len, uint32_t hash)
{
    uint64_t w0 = 0, w1 = 0;
    uint32_t empty = 0;

    port::intern_words(s, len, &w0, &w1);
    uint32_t id =
        probe(std::atomic_load_explicit(&table, std::memory_order_acquire), s,
              len, hash, w0, w1, &empty);
    if (id)
        return id;
    return insert(s, len, hash, w0, w1);
}

uint32_t intern_long(const char *s, size_t len)
{
    return port::vintern(s, len, port::intern_hash(s, len));
}

/* the id of s if interned, else 0 (no insert) */
uint32_t intern_find(const char *s, size_t len, uint32_t hash)
{
    uint64_t w0 = 0, w1 = 0;
    uint32_t empty = 0;

    port::intern_words(s, len, &w0, &w1);
    return probe(std::atomic_load_explicit(&table, std::memory_order_acquire),
                 s, len, hash, w0, w1, &empty);
}

/* bump allocator for copied spellings */
static std::atomic<size_t> copy_used;
static char *copy_buf;
constexpr auto COPY_MAX = 256u << 20;

uint32_t intern_copy(const char *s, size_t len)
{
    uint32_t h = port::intern_hash(s, len), id = port::intern_find(s, len, h);
    size_t off = 0;
    char *d = nullptr;

    if (id)
        return id;
    off =
        std::atomic_fetch_add(&copy_used, (len + 16) & ~static_cast<size_t>(7));
    d = copy_buf + off;

    if (off + len + 16 > COPY_MAX)
        port::intern_full();
    memcpy(d, s, len);
    return port::vintern(d, len, h);
}

size_t intern_spellings_keep(bool (*leaving)(const char *s))
{
    size_t moved = 0;
    port::mutex_lock(&table_lock);
    uint32_t count =
        std::atomic_load_explicit(&nent, std::memory_order_relaxed);
    for (uint32_t id = 1; id < count; id++) {
        port::Vident &e = port::intern_ents[id];
        if (!leaving(e.s))
            continue;
        size_t off = std::atomic_fetch_add(
            &copy_used, (e.len + 16) & ~static_cast<size_t>(7));
        if (off + e.len + 16 > COPY_MAX) {
            port::mutex_unlock(&table_lock);
            port::intern_full();
        }
        memcpy(copy_buf + off, e.s, e.len);
        /* (a lookup on another thread reads the old spelling or this one:
           the same bytes) */
        std::atomic_ref(e.s).store(copy_buf + off, std::memory_order_release);
        moved += e.len;
    }
    port::mutex_unlock(&table_lock);
    return moved;
}

uint32_t intern_cstr(const char *s)
{
    std::array<char, 80> b = {0};
    size_t n = strlen(s);

    if (n + 16 > sizeof(b))
        VBUG("vintern_cstr: string of 64 bytes or more");
    memcpy(b.data(), s, n);
    return port::intern_copy(b.data(), n);
}

uint32_t intern_count()
{
    return std::atomic_load(&nent) - 1;
}

static const char *const
    *preset; /* the names that take ids 1..npreset (a language's keywords) */
static size_t npreset;

void intern_preset(const char *const *names, size_t n)
{
    if (std::atomic_load_explicit(&table, std::memory_order_acquire))
        VBUG("keyword names registered after the first intern");
    preset = names;
    npreset = n;
}

static void init_once()
{
    /* lazily backed: only touched pages cost anything */
    std::atomic_store_explicit(&table, table_new(SLOT_BITS_FIRST),
                               std::memory_order_release);
    port::intern_ents = static_cast<port::Vident *>(
        reserve(MAX_ENT * sizeof(*port::intern_ents)));
    copy_buf = static_cast<char *>(reserve(COPY_MAX));
    for (size_t i = 0; i < npreset; i++) {
        uint32_t id = port::intern_cstr(preset[i]);

        if (id != i + 1) {
            VBUG("duplicate keyword in the preset names");
        }
    }
}

void intern_init()
{
    static port::Once once = PORT_ONCE_INIT;

    port::once(&once, init_once);
}

port::InternCache *intern_local()
{
    static thread_local port::InternCache *c;

    if (!c)
        c = static_cast<port::InternCache *>(reserve(sizeof(*c)));
    return c;
}

} // namespace port
