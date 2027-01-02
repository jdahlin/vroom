/* Unit test of common/block-arena.h: allocations of random sizes keep their bytes and are aligned, zeroed ones are zero
 * in blocks that were used before, a large one leaves the block in use as it is, and release() gives back every block,
 * with its size where the allocator takes it. */
#include "check.h"
#include "common/arena-allocator.h"
#include "common/block-arena.h"
#include <vector>

static uint64_t rng = 12345;
static uint64_t next(void) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return rng >> 33; }

static size_t blocks, bytes, taken;

/* dirty memory, so what has to be zero is made so */
struct Counted {
	static void *allocate(size_t n)
	{
		blocks++, bytes += n, taken++;
		return memset(common::HeapAllocator::allocate(n), 0xa5, n);
	}
	static void *allocate_zeroed(size_t n) { return memset(allocate(n), 0, n); }
	static void release(void *p, size_t n) { blocks--, bytes -= n; free(p); }
};
struct Fresh : Counted {	/* as a mapping: zero, and says so */
	static constexpr bool zeroed = true;
	static void *allocate(size_t n) { return memset(Counted::allocate(n), 0, n); }
};

template <typename Arena> static void arena_test(size_t most)
{
	enum { COUNT = 3000 };
	static unsigned char *at[COUNT];
	static size_t size[COUNT];
	Arena arena = {};

	for (int round = 0; round < 3; round++) {
		for (int i = 0; i < COUNT; i++) {
			size_t n = next() % 20 ? next() % 100 : next() % most;
			bool zeroed = next() & 1;
			unsigned char *p = (unsigned char *)(zeroed ? arena.allocate_zeroed(n) : arena.allocate(n));

			CHECK(p && !((uintptr_t)p & 15));
			for (size_t k = 0; zeroed && k < n; k++) CHECK(!p[k]);
			if (n) memset(p, i & 0xff, n);
			at[i] = p, size[i] = n;
		}
		for (int i = 0; i < COUNT; i++)
			for (size_t k = 0; k < size[i]; k++) CHECK(at[i][k] == (i & 0xff));
		arena.release();
	}
}

int main(void)
{
	arena_test<common::BlockArena<>>(200000);
	arena_test<common::BlockArena<1024>>(5000);
	arena_test<common::BlockArena<4096, Counted>>(9000);
	CHECK(!blocks && !bytes);
	arena_test<common::BlockArena<4096, Fresh>>(9000);
	CHECK(!blocks && !bytes);

	{	/* a large allocation has a block of its own; the current one goes on */
		common::Owned<common::BlockArena<4096, Counted>> arena;
		char *a = (char *)arena.allocate(16);

		taken = 0;
		memset(arena.allocate(100000), 1, 100000);
		CHECK(taken == 1 && arena.allocate(16) == a + 16 && taken == 1);
	}
	CHECK(!blocks);
	{	/* the last allocation grows where it is, another one moves, and what follows a shorter one is zero */
		common::Owned<common::BlockArena<4096, Fresh>> arena;
		char *a = (char *)arena.reallocate(NULL, 0, 20);

		memset(a, 7, 20);
		CHECK(arena.reallocate(a, 20, 200) == a && a[19] == 7);
		memset(a, 7, 200);
		CHECK(arena.reallocate(a, 200, 10) == a);
		char *z = (char *)arena.allocate_zeroed(64);
		for (int i = 0; i < 64; i++) CHECK(!z[i]);
		char *moved = (char *)arena.reallocate(a, 200, 400);
		CHECK(moved != a && moved[199] == 7);
		char *large = (char *)arena.reallocate(moved, 400, 100000);
		CHECK(large != moved && large[199] == 7);
	}
	CHECK(!blocks);

	{	/* a standard vector */
		common::Owned<common::BlockArena<4096, Counted>> arena;
		std::vector<int, common::ArenaAllocator<int, common::BlockArena<4096, Counted>>> v(arena), w(arena);

		for (int i = 0; i < 5000; i++) {
			v.push_back(i);
			if (i % 3 == 0) w.push_back(-i);
		}
		v.push_back(v[1]);	/* (an element of its own) */
		for (int i = 0; i < 5000; i++) CHECK(v[i] == i);
		CHECK(v.back() == 1 && w.size() == 1667 && w[1666] == -4998);
		w = std::move(v);
		CHECK(w.size() == 5001 && v.empty());
	}
	CHECK(!blocks);
	return check_failures;
}
