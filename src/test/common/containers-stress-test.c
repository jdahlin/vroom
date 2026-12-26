/* The shared containers together, as the compiler, the assembler and the linker use them: vectors, maps, sets and indexes
 * that grow in turn in one region, one arena or the heap, each against a plain array; scopes that give a region's memory
 * back; names that are interned, laid out, written to a buffer and read back; and all of it in several threads, which also
 * share a table and hand containers to each other.  An overlap, a lost entry or a handle kept from before a growth shows
 * as a wrong value, or as a report of the sanitizer.  Built with ASan and UBSan, and once more with TSan.
 * common-test: threads */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "common/block-arena.h"
#include "common/buffer.h"
#include "common/hash-table.h"
#include "common/leb128.h"
#include "common/region.h"
#include "common/string-table.h"
#include "common/vector.h"
#include "port/sync.h"
#include "port/thread.h"

enum { THREADS = 4, KEYS = 600, MOST = 1500 };

struct Random {
	uint64_t state;
	uint32_t below(uint32_t n)
	{
		state = state * 6364136223846793005ull + 1442695040888963407ull;
		return (uint32_t)(state >> 33) % n;
	}
};

static bool poisoned(const void *p)
{
#if VCC_ASAN
	return __asan_address_is_poisoned(p);
#else
	(void)p;
	return true;
#endif
}

/* ---- where the containers' memory comes from ---- */

using Arena = common::BlockArena<4096>;
struct ArenaAllocator {
	Arena *arena;
	void *allocate(size_t n) const { return arena->allocate(n); }
	void *allocate_zeroed(size_t n) const { return arena->allocate_zeroed(n); }
	static void release(void *p, size_t n) { common::region_memory_release(p, n); }
};

/* ---- a container and what it should hold ---- */

struct Wide {
	uint64_t a;
	uint32_t b, c, d;
	uint8_t e;
};
static bool operator==(const Wide &x, const Wide &y) { return x.a == y.a && x.b == y.b && x.c == y.c && x.d == y.d && x.e == y.e; }
static void make(uint32_t from, uint8_t *to) { *to = (uint8_t)from; }
static void make(uint32_t from, uint32_t *to) { *to = from; }
static void make(uint32_t from, Wide *to) { *to = {.a = from * 0x9e3779b97f4a7c15ull, .b = from, .c = ~from, .d = from / 3, .e = (uint8_t)from}; }

template <typename T, typename Memory> struct CheckedVector {
	common::vector<T, Memory> v;
	T model[MOST + 40];
	uint32_t n;

	void start(Memory memory) { v = common::vector<T, Memory>(memory), n = 0; }
	void step(Random *random)
	{
		T x;
		uint32_t at = n ? random->below(n) : 0, more = random->below(40);

		make(random->below(1u << 30), &x);
		switch (n >= MOST ? 5 + random->below(3) : random->below(8)) {
		case 0:
			v.push_back(x), model[n++] = x;
			break;
		case 1:	/* an element of its own, which the growth moves */
			if (n) v.push_back(v[at]), model[n] = model[at], n++;
			break;
		case 2:
			v.append_range(common::vspan(&x, 1)), model[n++] = x;
			for (T *to = v.extend(more), *end = to + more; to < end; to++) *to = x, model[n++] = x;
			break;
		case 3:
			v.insert(v.begin() + at, x);
			memmove(static_cast<void *>(model + at + 1), model + at, (n - at) * sizeof(T));
			model[at] = x, n++;
			break;
		case 4:
			v.resize(n + more, x);
			for (uint32_t i = 0; i < more; i++) model[n++] = x;
			break;
		case 5:
			if (!n) break;
			v.erase(v.begin() + at), n--;
			memmove(static_cast<void *>(model + at), model + at + 1, (n - at) * sizeof(T));
			break;
		case 6:
			if (n) v.pop_back(), n--;
			break;
		default:
			if (random->below(100)) break;
			if (random->below(2)) v.clear();
			else v.release();
			n = 0;
		}
		CHECK(v.size() == n && (!n || (v.back() == model[n - 1] && v[at < n ? at : 0] == model[at < n ? at : 0])));
	}
	void check() const
	{
		CHECK(v.size() == n);
		for (uint32_t i = 0; i < n; i++) CHECK(v[i] == model[i]);
	}
};

template <typename Memory> struct CheckedTables {
	common::unordered_map<uint32_t, Wide, common::hash<uint32_t>, common::equal_to<uint32_t>, Memory> map;
	common::unordered_set<uint64_t, common::hash<uint64_t>, common::equal_to<uint64_t>, Memory> set;
	common::BasicHashIndex<common::IndexSlot, Memory> index;
	common::BasicHashIndex<common::ClearableIndexSlot, Memory> clearable;
	uint32_t value[KEYS];
	bool there[KEYS];
	uint32_t n;

	void start(Memory memory)
	{
		map = decltype(map)(memory), set = decltype(set)(memory);
		index = decltype(index)(memory), clearable = decltype(clearable)(memory);
		empty();
	}
	void empty() { memset(there, 0, sizeof there), n = 0; }
	static uint64_t wide_key(uint32_t key) { return (uint64_t)key << 32 | (key + 1); }
	static uint32_t hash(uint32_t key) { return common::hash_u64(key) & 0xffff003f; }	/* (many collide) */
	void step(Random *random)
	{
		uint32_t key = random->below(KEYS), v = random->below(1u << 30);
		auto same = [key](uint32_t i) { return i == key; };
		Wide wide;

		make(v, &wide);
		if (!random->below(3000)) {
			if (random->below(2)) map.clear(), set.clear(), index.clear(), clearable.clear();
			else map.release(), set.release(), index.release(), clearable.release();
			empty();
		} else if (random->below(3)) {
			map.insert_or_assign(key, wide);
			CHECK(set.insert(wide_key(key)).second == !there[key]);
			CHECK(index.try_emplace(hash(key), key, same).added == !there[key]);
			CHECK(clearable.try_emplace(hash(key), key, same).added == !there[key]);
			n += !there[key], there[key] = true, value[key] = v;
		} else {
			CHECK(map.erase(key) == (uint32_t)there[key] && set.erase(wide_key(key)) == (uint32_t)there[key]);
			if (there[key]) index.erase(hash(key), key), clearable.erase(hash(key), key), n--;
			there[key] = false;
		}
		CHECK(map.size() == n && set.size() == n && index.size() == n && clearable.size() == n);
	}
	void check() const
	{
		uint32_t met = 0;

		for (uint32_t key = 0; key < KEYS; key++) {
			auto same = [key](uint32_t i) { return i == key; };
			uint32_t want = there[key] ? key : common::no_index;
			auto at = map.find(key);
			Wide wide;

			make(value[key], &wide);
			CHECK((at != map.end()) == there[key] && (!there[key] || at->second == wide));
			CHECK(set.contains(wide_key(key)) == there[key]);
			CHECK(index.find(hash(key), same) == want && clearable.find(hash(key), same) == want);
		}
		for (const auto &entry : map) met += there[entry.first];
		for (uint64_t key : set) met += there[key >> 32];
		CHECK(met == 2 * n);
	}
};

template <typename Memory> struct Mixed {
	CheckedVector<uint8_t, Memory> bytes[3];
	CheckedVector<uint32_t, Memory> words[3];
	CheckedVector<Wide, Memory> wides[3];
	CheckedTables<Memory> tables[2];

	void start(Memory memory)
	{
		for (int i = 0; i < 3; i++) bytes[i].start(memory), words[i].start(memory), wides[i].start(memory);
		for (auto &t : tables) t.start(memory);
	}
	void run(Random *random, int steps)
	{
		for (int k = 0; k < steps; k++) {
			uint32_t which = random->below(3);

			bytes[which].step(random), words[which].step(random), wides[which].step(random);
			tables[which & 1].step(random);
			if (!(k & 1023)) check();
		}
		check();
	}
	void check() const
	{
		for (int i = 0; i < 3; i++) bytes[i].check(), words[i].check(), wides[i].check();
		for (const auto &t : tables) t.check();
	}
	void release()
	{
		for (int i = 0; i < 3; i++) bytes[i].v.release(), words[i].v.release(), wides[i].v.release();
		for (auto &t : tables) t.map.release(), t.set.release(), t.index.release(), t.clearable.release();
	}
};

/* (too large for a thread's stack) */
template <typename T> static T *allocated(void) { return static_cast<T *>(common::HeapAllocator::allocate_zeroed(sizeof(T))); }

static void heap_test(Random *random)
{
	auto *mixed = allocated<Mixed<common::HeapAllocator>>();

	mixed->start({});
	mixed->run(random, 6000);
	mixed->release();
	free(mixed);
}

static void arena_test(Random *random)
{
	auto *mixed = allocated<Mixed<ArenaAllocator>>();
	Arena arena = {};

	for (int round = 0; round < 2; round++) {
		mixed->start({&arena});
		mixed->run(random, 3000);
		arena.release();
	}
	free(mixed);
}

/* containers that live on while those of a scope inside come and go behind them in the region */
static void region_test(Random *random)
{
	enum { BYTES = 24 << 20 };
	auto *outer = allocated<Mixed<common::RegionAllocator>>(), *inner = allocated<Mixed<common::RegionAllocator>>();
	void *base = malloc(BYTES);
	common::Region region;

	CHECK(base);
	common::region_init(&region, base, BYTES, "the test's region is full");
	for (int round = 0; round < 2; round++) {
		outer->start({&region});
		for (int scope = 0; scope < 4; scope++) {
			outer->run(random, 700);
			size_t mark = region.used;
			inner->start({&region});
			inner->run(random, 700);
			outer->check();
			vregion_truncate(&region, mark);
			CHECK(poisoned(region.base + mark));
		}
		outer->check();
		vregion_truncate(&region, 0);
	}
	vregion_unpoison(&region);
	free(base);
	free(inner);
	free(outer);
}

/* memory that a region's containers have left is not to be used */
static void stale_test(void)
{
	alignas(64) static char base[1 << 16];
	common::Region region;

	common::region_init(&region, base, sizeof base, "full");
	common::vector<uint32_t, common::RegionAllocator> v({&region});
	for (uint32_t i = 0; i < 8; i++) v.push_back(i);
	const uint32_t *before = v.data();
	CHECK(!VCC_ASAN || !poisoned(before));
	v.push_back(8);
	CHECK(v.data() != before && poisoned(before) && poisoned(before + 7));

	common::unordered_map<uint32_t, uint32_t, common::hash<uint32_t>, common::equal_to<uint32_t>, common::RegionAllocator> map({&region});
	map[1] = 1;
	const void *entry = &map.find(1)->second;
	map.reserve(100);
	CHECK(poisoned(entry) && map[1] == 1 && v[8] == 8);
	vregion_truncate(&region, 0);
	CHECK(poisoned(v.data()));
	vregion_unpoison(&region);

	common::Owned<Arena> arena;
	const char *p = (const char *)arena.allocate(8);
	CHECK((!VCC_ASAN || !poisoned(p + 7)) && poisoned(p + 8));
}

/* ---- names: interned, laid out, written, read back ---- */

struct Name {
	const char *text;
	uint32_t length, offset;
};

static void names_test(Random *random)
{
	enum { COUNT = 3000 };
	common::Owned<Arena> texts;
	common::Owned<common::vector<Name>> names;
	common::Owned<common::vector<uint32_t>> uses;	/* names[] of each occurrence */
	common::Owned<common::vector<common::StringRef>> strings;
	common::Owned<common::HashIndex> index;
	common::Owned<common::unordered_map<common::StringKey, uint32_t>> by_name;
	char start[64];
	common::Buffer out;

	for (int k = 0; k < COUNT; k++) {
		char text[24];
		uint32_t length = random->below(sizeof text);

		for (uint32_t i = 0; i < length; i++) text[i] = (char)('a' + random->below(i ? 2 : 9));
		uint32_t hash = common::hash_bytes(text, length);
		auto [at, added] = index.try_emplace(hash, names.size(), [&](uint32_t i) {
			return names[i].length == length && !memcmp(names[i].text, text, length); });
		if (added) {
			char *kept = (char *)texts.allocate(length);

			memcpy(kept, text, length);
			names.push_back({.text = kept, .length = length, .offset = 0});
		}
		CHECK(by_name.try_emplace(common::string_key(names[at].text, length), at).second == added);
		uses.push_back(at);
	}
	CHECK(by_name.size() == names.size() && index.size() == names.size());

	/* (the table writes to the entries: they do not move from here on) */
	for (Name &name : names) strings.push_back({.s = name.text, .n = name.length, .out = &name.offset});
	uint32_t size = common::string_table_layout(strings.data(), strings.size(), 1);
	common::Owned<common::vector<uint8_t>> table;
	table.resize(size);
	common::string_table_fill(table.data(), strings.data(), strings.size(), 0);

	common::buffer_inline(&out, start, sizeof start);
	for (uint32_t use : uses) {
		uint8_t number[10];

		common::buffer_append(&out, number, common::leb128_unsigned_store(number, names[use].offset));
		common::buffer_append(&out, number, common::leb128_signed_store(number, -(int64_t)names[use].length));
		common::buffer_format_append(&out, "%.*s", (int)names[use].length, names[use].text);
	}
	const uint8_t *in = (const uint8_t *)out.p, *end = in + out.n;
	for (uint32_t use : uses) {
		uint64_t offset = 0;
		int64_t length = 0;

		CHECK(common::leb128_unsigned_load(&in, end, &offset) && common::leb128_signed_load(&in, end, &length));
		length = -length;
		CHECK((uint32_t)length == names[use].length && offset + (uint64_t)length < table.size() && end - in >= length);
		CHECK(!memcmp(in, names[use].text, (size_t)length) && !memcmp(&table[offset], in, (size_t)length) && !table[offset + (uint64_t)length]);
		auto found = by_name.find(common::string_key((const char *)in, (uint32_t)length));
		CHECK(found != by_name.end() && found->second == use);
		in += length;
	}
	CHECK(in == end);
	common::buffer_release(&out);
}

/* ---- between threads ---- */

/* entries that the threads publish in one table, each made in its thread's arena */
struct Shared {
	uint64_t key, check;
};
enum { SHARED_BITS = 12, SHARED_KEYS = 3000 };
static std::atomic<Shared *> shared[1 << SHARED_BITS];
static Shared *seen[THREADS][SHARED_KEYS];
static Arena shared_arena[THREADS];

static void publish(Random *random, int thread)
{
	uint32_t first = random->below(SHARED_KEYS);

	for (uint32_t i = 0; i < SHARED_KEYS; i++) {
		uint64_t key = (first + i) % SHARED_KEYS;
		Shared *entry = common::atomic_table_get(shared, SHARED_BITS, key * 0x9e3779b97f4a7c15ull, 1u << SHARED_BITS,
			[&](const Shared *e) { return e->key == key; },
			[&] { auto *e = (Shared *)shared_arena[thread].allocate(sizeof(Shared)); *e = {.key = key, .check = ~key}; return e; });

		CHECK(entry && entry->key == key && entry->check == ~key);
		seen[thread][key] = entry;
	}
}

/* containers that one thread fills and another reads and releases */
struct Parcel {
	common::vector<uint32_t> numbers;
	common::unordered_map<uint32_t, uint32_t> squares;
	common::Buffer text;
};
static port::Mutex parcels_lock = PORT_MUTEX_INIT;
static common::vector<Parcel> parcels;
enum { PARCELS = 60 };

static void pass_parcels(Random *random)
{
	for (int sent = 0, received = 0; received < PARCELS;) {
		if (sent < PARCELS) {
			Parcel p = {};
			uint32_t n = 1 + random->below(500);

			for (uint32_t i = 0; i < n; i++) p.numbers.push_back(i ^ n), p.squares[i] = i * i, common::buffer_format_append(&p.text, "%u;", i);
			port::mutex_lock(&parcels_lock);
			parcels.push_back(p);
			port::mutex_unlock(&parcels_lock);
			sent++;
		}
		Parcel p = {};
		port::mutex_lock(&parcels_lock);
		bool any = !parcels.empty();
		if (any) {
			auto at = parcels.begin() + random->below(parcels.size());
			p = *at;
			parcels.erase(at);
		}
		port::mutex_unlock(&parcels_lock);
		if (!any) {
			port::thread_yield();
			continue;
		}
		uint32_t n = p.numbers.size();
		const char *text = p.text.p;
		CHECK(n && p.squares.size() == n);
		for (uint32_t i = 0; i < n; i++) {
			CHECK(p.numbers[i] == (i ^ n) && p.squares.find(i)->second == i * i);
			CHECK((uint32_t)strtoul(text, nullptr, 10) == i);
			text = strchr(text, ';') + 1;
		}
		CHECK(text == p.text.p + p.text.n);
		p.numbers.release(), p.squares.release(), common::buffer_release(&p.text);
		received++;
	}
}

static void thread_run(int thread)
{
	Random random = {.state = 1000 + (uint64_t)thread};

	publish(&random, thread);
	pass_parcels(&random);
	heap_test(&random);
	arena_test(&random);
	region_test(&random);
	for (int i = 0; i < 3; i++) names_test(&random);
}

int main(void)
{
	port::OwnedThread thread[THREADS];

	stale_test();
	for (int i = 0; i < THREADS; i++) thread[i] = port::OwnedThread(thread_run, i);
	for (auto &t : thread) t.join();
	for (const auto &of : seen)
		for (int key = 0; key < SHARED_KEYS; key++) CHECK(of[key] == seen[0][key]);
	CHECK(parcels.empty());
	parcels.release();
	for (Arena &arena : shared_arena) arena.release();
	return check_failures;
}
