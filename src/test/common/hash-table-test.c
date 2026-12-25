/* Unit test of common/hash-table.h: each table against a plain array over random operations, growth, clearing (which
 * keeps the memory and starts small again), the generations running out, entries that move themselves, and a table
 * several threads add to.
 * common-test: threads */
#include <string.h>
#include "check.h"
#include "common/hash-table.h"
#include "port/thread.h"

static uint64_t rng = 12345;
static uint64_t next(void) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return rng >> 33; }

enum { KEYS = 4096 };

struct Colliding {	/* four buckets for everything */
	uint32_t operator()(uint32_t key) const { return key & 3; }
};

template <typename Map> static void map_test(uint32_t keys, int rounds)
{
	static uint32_t value[KEYS];
	static bool there[KEYS];
	common::Owned<Map> map;
	const Map &constant = map;

	CHECK(map.empty() && !map.contains(0) && map.find(1) == map.end() && !(constant.begin() != constant.end()));
	for (int round = 0; round < rounds; round++) {
		uint32_t n = 0, limit = 1 + (uint32_t)(next() % keys);

		memset(there, 0, sizeof there);
		for (int k = 0; k < 3 * (int)limit; k++) {
			uint32_t key = (uint32_t)(next() % limit), v = (uint32_t)next();
			bool added;

			switch (next() % 5) {
			case 0: {
				auto [at, made] = map.try_emplace(key, v);
				added = made;
				CHECK(at->first == key && at->second == (there[key] ? value[key] : v));
				v = at->second;
				break;
			}
			case 1:
				added = map.insert_or_assign(key, v).second;
				break;
			case 2:
				added = !map.contains(key);
				if (added) { CHECK(map[key] == 0); }
				map[key] = v;
				break;
			case 3:
				CHECK(map.erase(key) == (there[key] ? 1u : 0u));
				n -= there[key];
				there[key] = false;
				CHECK(map.size() == n && !map.contains(key));
				continue;
			default:
				CHECK(map.contains(key) == there[key]);
				if (there[key]) CHECK(constant.find(key)->second == value[key]);
				continue;
			}
			CHECK(added == !there[key]);
			n += !there[key];
			there[key] = true;
			value[key] = v;
			CHECK(map.size() == n && (uint64_t)n * 4 <= (uint64_t)map.bucket_count() * 3);
		}
		uint32_t met = 0;
		for (const auto &entry : constant) {
			CHECK(entry.first < limit && there[entry.first] && value[entry.first] == entry.second);
			met++;
		}
		CHECK(met == n);
		common::Owned<Map> copy;
		copy[KEYS] = 1;
		copy.clone_from(map);
		CHECK(copy.size() == n);
		for (uint32_t key = 0; key < limit; key++)
			CHECK(map.contains(key) == there[key] && copy.contains(key) == there[key]);
		copy[KEYS] = 1;	/* its own memory */
		CHECK(!map.contains(KEYS));
		map.clear();
		CHECK(map.empty() && !map.contains(0) && !(map.begin() != map.end()));
	}
}

/* a table whose generation is about to run out */
struct Late : common::unordered_map<uint32_t, uint32_t> {
	void age(uint32_t to)
	{
		for (uint32_t i = 0; i < allocated; i++)
			if (slots[i].taken(generation)) slots[i].take(to);
		generation = to;
	}
};

static void generations_test(void)
{
	common::Owned<Late> map;

	for (uint32_t i = 0; i < 5000; i++) map[i] = i;
	map.clear();
	for (uint32_t i = 0; i < 150; i++) map[i] = i + 1;
	CHECK(map.bucket_count() == 256);
	map.age(UINT32_MAX);
	for (uint32_t i = 150; i < 3000; i++) map[i] = i + 1;	/* spreads over the memory it has */
	CHECK(map.size() == 3000);
	for (uint32_t i = 0; i < 3000; i++) CHECK(map.contains(i) && map[i] == i + 1);
	CHECK(!map.contains(3000) && !map.contains(4999));
	map.age(UINT32_MAX);
	map.clear();
	CHECK(map.empty());
	for (uint32_t i = 0; i < 5000; i++) CHECK(!map.contains(i));
}

template <typename Index> static void index_test(void)
{
	static uint32_t record[KEYS];
	common::Owned<Index> index;

	for (int round = 0; round < 4; round++) {
		uint32_t n = 0;

		CHECK(index.find(1, [](uint32_t) { return true; }) == common::no_index);
		for (int k = 0; k < KEYS; k++) {
			uint32_t v = (uint32_t)(next() % 3000);
			auto same = [&](uint32_t i) { return record[i] == v; };
			uint32_t hash = common::hash_u64(v) & (round ? ~0u : 7), was = index.find(hash, same);	/* (round 0: collisions) */
			auto [at, added] = index.try_emplace(hash, n, same);

			CHECK(added == (was == common::no_index) && (added || at == was));
			if (added) { CHECK(at == n); record[n++] = v; }
			CHECK(record[at] == v && index.size() == n);
		}
		index.clear();
	}
	index.insert(5, 0);
	CHECK(index.find(5, [](uint32_t) { return true; }) == 0);
	CHECK(index.find(5, [](uint32_t) { return false; }) == common::no_index);
}

/* scopes, each hiding what the one around it has and leaving it as it was; the hash is one of few */
template <typename Index> static void scopes_test(void)
{
	static uint32_t record[KEYS], hidden[KEYS];
	common::Owned<Index> index;

	for (int round = 0; round < 200; round++) {
		uint32_t n = 0, expected[64];

		for (uint32_t &e : expected) e = common::no_index;
		for (int k = 0; k < 400; k++) {
			uint32_t v = (uint32_t)(next() % 64), hash = v % 13 * 7;
			auto same = [&](uint32_t i) { return record[i] == v; };

			CHECK(index.find(hash, same) == expected[v]);
			if (next() % 5 < 3) {
				hidden[n] = expected[v];
				record[n] = v;
				if (hidden[n] == common::no_index) index.insert(hash, n);
				else index.replace(hash, hidden[n], n);
				expected[v] = n++;
			} else if (n) {
				uint32_t last = record[--n];
				if (hidden[n] == common::no_index) index.erase(last % 13 * 7, n);
				else index.replace(last % 13 * 7, n, hidden[n]);
				expected[last] = hidden[n];
			}
		}
		index.clear();
	}
}

/* slots whose memory was copied elsewhere, as a snapshot's */
static void relocate_test(void)
{
	common::HashIndex index{};
	auto any = [](uint32_t) { return true; };

	for (uint32_t i = 0; i < 100; i++) index.insert(i * 977, i);
	void *old = nullptr;
	index.relocate([&](auto *slots) {
		old = slots;
		size_t bytes = index.bucket_count() * sizeof *slots;
		auto *moved = static_cast<decltype(slots)>(malloc(bytes));
		memcpy(static_cast<void *>(moved), slots, bytes);
		return moved;
	}, {});
	free(old);
	for (uint32_t i = 100; i < 500; i++) index.insert(i * 977, i);
	for (uint32_t i = 0; i < 500; i++) CHECK(index.find(i * 977, any) == i);
	index.release();
}

constexpr const char *words[] = { "alpha", "beta", "gamma", "Delta" };
constexpr common::FixedHashIndex<8, uint8_t> make_words()
{
	common::FixedHashIndex<8, uint8_t> index;
	for (uint32_t i = 0; i < 4; i++)
		index.insert(common::hash_spelling_caseless(words[i], i == 1 ? 4 : 5), i);
	return index;
}
constexpr auto word_index = make_words();	/* at compile time */

static uint32_t word(const char *s)
{
	return word_index.find(common::hash_spelling_caseless(s, strlen(s)), [&](uint32_t i) { return !strcasecmp(words[i], s); });
}

/* threads that publish the same values */
static std::atomic<uint64_t *> shared[1 << 10];
static uint64_t *published(uint64_t v, uint32_t limit, bool make)
{
	return common::atomic_table_get(shared, 10, v * 0x9e3779b97f4a7c15ull, limit, [&](const uint64_t *e) { return *e == v; },
		[&]() -> uint64_t * { if (!make) return nullptr; auto *p = static_cast<uint64_t *>(malloc(8)); *p = v; return p; });
}
static void *publish(void *seen)
{
	for (uint64_t v = 0; v < 900; v++)
		static_cast<uint64_t **>(seen)[v] = published(v, 1 << 10, true);
	return nullptr;
}

static void atomic_test(void)
{
	static uint64_t *seen[4][900];
	port::OwnedThread thread[4];

	CHECK(!published(3, 1 << 10, false));
	for (int i = 0; i < 4; i++) thread[i] = port::OwnedThread(publish, seen[i]);
	for (int i = 0; i < 4; i++) thread[i].join();
	for (uint64_t v = 0; v < 900; v++)
		for (int i = 0; i < 4; i++) CHECK(*seen[i][v] == v && seen[i][v] == seen[0][v]);
	for (uint64_t v = 900; v < 1024; v++) CHECK(published(v, 1 << 10, true));
	CHECK(!published(5000, 1 << 10, true) && published(77, 1 << 10, true) == seen[0][77]);	/* full */
}

int main(void)
{
	map_test<common::unordered_map<uint32_t, uint32_t>>(KEYS, 40);
	map_test<common::unordered_map<uint32_t, uint32_t, Colliding>>(200, 40);
	generations_test();
	index_test<common::HashIndex>();
	index_test<common::ClearableHashIndex>();
	scopes_test<common::HashIndex>();
	scopes_test<common::ClearableHashIndex>();
	relocate_test();
	atomic_test();

	common::Owned<common::unordered_set<const char *>> set;
	CHECK(set.insert(words[0]).second && !set.insert(words[0]).second && set.contains(words[0]) && !set.contains(words[1]));
	common::Owned<common::unordered_set<const char *>> moved = std::move(set);
	CHECK(moved.contains(words[0]) && set.empty() && !set.contains(words[0]));
	set = std::move(moved);
	CHECK(set.contains(words[0]) && moved.empty());

	common::unordered_map<uint32_t, uint32_t> zero;	/* as in a structure cleared by memset */
	memset(static_cast<void *>(&zero), 0, sizeof zero);
	zero.reserve(1000);
	uint32_t room = zero.bucket_count();
	for (uint32_t i = 0; i < 1000; i++) zero[i] = i;
	CHECK(zero.bucket_count() == room && zero.size() == 1000);
	zero.try_emplace(5000, zero.find(7)->second);
	CHECK(zero[5000] == 7);
	{	/* a key that is an entry of the table itself, while the table grows */
		common::Owned<common::unordered_map<uint32_t, uint32_t>> self;
		self[0] = 1;
		for (uint32_t i = 1; i < 3000; i++) self[self[i - 1]] = i + 1;
		CHECK(self.size() == 3000 && self[2999] == 3000);
		self.clone_from(self);
		CHECK(self.size() == 3000 && self[1234] == 1235);
	}
	{	/* keys that differ in their high bits alone take different slots */
		static bool taken[1 << 12];
		uint32_t used = 0;
		for (uint32_t i = 0; i < 1 << 12; i++) {
			uint32_t slot = common::hash_u64(common::pair_key(i << 12, 7)) & ((1 << 12) - 1);
			used += !taken[slot];
			taken[slot] = true;
		}
		CHECK(used > 1 << 11);
	}
	zero.release();
	CHECK(zero.empty() && !zero.contains(1));

	CHECK(word("ALPHA") == 0 && word("beta") == 1 && word("delta") == 3 && word("epsilon") == common::no_index);
	return check_failures;
}
