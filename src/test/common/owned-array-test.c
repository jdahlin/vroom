/* Unit test of common/owned-array.h and common/stable-array.h, with memory of the test's own: what the arrays call of it,
   growth from 16 (exact under ASan), a value that is the array's own element, runs, clones and snapshots, elements that stay. */
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "common/owned-array.h"
#include "common/stable-array.h"

static int allocated, released, made, mapped, unmapped, closed;

/* malloc's, counted; a snapshot is a copy, and there is one at a time */
struct TestMemory {
	static inline char *published;
	static inline size_t published_bytes;

	static void *allocate(size_t bytes)
	{
		allocated++;
		return malloc(bytes);
	}
	static void *allocate_zeroed(size_t bytes)
	{
		allocated++;
		return calloc(1, bytes);
	}
	static void *reallocate(void *p, size_t bytes)
	{
		allocated += !p;
		return realloc(p, bytes);
	}
	static void release(void *p)
	{
		released += p != nullptr;
		free(p);
	}
	static int snapshot_make(const void *p, size_t bytes)
	{
		made++;
		published = static_cast<char *>(malloc(bytes));
		memcpy(published, p, bytes);
		published_bytes = bytes;
		return 7;
	}
	static void *snapshot_map(int snapshot, size_t bytes, size_t room)
	{
		CHECK(snapshot == 7 && bytes == published_bytes && room >= bytes);
		mapped++;
		char *p = static_cast<char *>(malloc(room));
		memcpy(p, published, bytes);
		return p;
	}
	static void snapshot_unmap(void *p, size_t)
	{
		unmapped++;
		free(p);
	}
	static void snapshot_close(int snapshot)
	{
		CHECK(snapshot == 7);
		closed++;
		free(published);
	}
};

/* one array's address space: a block of malloc's */
class TestSpace : public TestMemory
{
  public:
	static constexpr size_t bytes = 1 << 20;
	void *base()
	{
		return start;
	}
	bool is_mapped() const
	{
		return replaced;
	}
	void *map(int snapshot, size_t n)
	{
		free(start);
		start = snapshot_map(snapshot, n, bytes);
		replaced = true;
		return start;
	}
	void protect(size_t)
	{
	}
	void release(size_t used)
	{
		released_bytes = used;
		free(start);
	}
	static inline size_t released_bytes;

  private:
	void *start = malloc(bytes);
	bool replaced = false;
};

/* an index of one table, as the C++ front end's are */
struct Row {
	uint32_t number;
};
static size_t table_slot(Row row)
{
	return row.number;
}

template <typename Array> static bool fails_at(Array &array, size_t i)
{
	jmp_buf jump;

	if (setjmp(jump)) {
		common::job_jb = nullptr;
		common::job_fail_fd = 2;
		return true;
	}
	common::job_jb = &jump;
	common::job_fail_fd = -1; /* the expected error, unprinted */
	(void)array[i];
	common::job_jb = nullptr;
	common::job_fail_fd = 2;
	return false;
}

static void growth_check()
{
	common::OwnedArray<int, size_t, TestMemory> array;

	for (int i = 0; i < 5000; i++) {
		array.append(i);
		if (i == 0)
			CHECK(array.room() == (VCC_ASAN ? 1u : 16u));
	}
	CHECK(array.size() == 5000 && array[4999] == 4999 && array.back() == 4999);
	while (array.size() < array.room())
		array.append(1);
	array.append(array[7]); /* its own element, which the growth moves */
	CHECK(array.back() == 7);
	const auto &constant = array;
	CHECK(!fails_at(constant, array.size() - 1) && fails_at(constant, array.size()));
	array.truncate(3);
	array.resize_zeroed(20000);
	CHECK(array[2] == 2 && array[3] == 0 && array[19999] == 0);
	/* a run is read through the array, which may move meanwhile */
	auto run = array.run(1, 2);
	array.reserve(100000);
	CHECK(run.size() == 2 && run[0] == 1 && run[1] == 2);
	auto taken = static_cast<decltype(array) &&>(array);
	CHECK(array.empty() && taken.size() == 20000);
}

static void clone_check()
{
	common::OwnedArray<int, size_t, TestMemory> array, small, first, second;

	small.append(3);
	first.clone_from(small);
	CHECK(first.size() == 1 && first[0] == 3 && made == 0);
	for (int i = 0; i < 100000; i++)
		array.append(i);
	first.clone_from(array);
	second.clone_from(array);
	CHECK(made == 1 && mapped == 2); /* published once */
	first[5] = 0;
	CHECK(first.size() == 100000 && first[99999] == 99999 && second[5] == 5 && array[5] == 5);
	while (first.size() < first.room())
		first.append(1);
	first.append(2); /* past the mapping: to the heap */
	CHECK(unmapped == 1 && first[4] == 4 && first.back() == 2);
}

/* the published pages go with the elements they are, and an array cloned from itself stays */
static void moved_check()
{
	common::OwnedArray<int, size_t, TestMemory> array, clone;

	array.append(9);
	array.clone_from(array);
	CHECK(array.size() == 1 && array[0] == 9);
	array.resize_zeroed(100000);
	clone.clone_from(array);
	int before = made, shut = closed;
	common::OwnedArray<int, size_t, TestMemory> next;
	next.resize_zeroed(100000);
	next[0] = 8;
	array = static_cast<decltype(next) &&>(next);
	CHECK(closed == shut + 1); /* the old elements' pages */
	clone.clone_from(array);
	CHECK(made == before + 1 && clone[0] == 8);
	auto taken = static_cast<decltype(array) &&>(array);
	array.resize_zeroed(100000);
	array[0] = 6;
	clone.clone_from(taken);
	CHECK(made == before + 1 && clone[0] == 8); /* published already */
}

/* the default memory has no snapshots: a copy, whatever the size */
static void heap_check()
{
	common::OwnedArray<char, Row> array, clone;

	memset(array.extend(200000), 'x', 200000);
	array.append('y');
	clone.clone_from(array);
	CHECK(clone.size() == 200001 && clone.data() != array.data() && clone[Row{200000}] == 'y');
}

static void stable_check()
{
	{
		common::StableArray<int, size_t, TestSpace> array;
		int *first = &array.append(1);
		for (int i = 2; i <= 20000; i++)
			array.append(i);
		CHECK(first == array.data() && *first == 1 && array.size() == 20000 && array.back() == 20000);
		CHECK(array.run(9, 2)[1] == 11);
		common::StableArray<int, size_t, TestSpace> clone;
		int before = mapped;
		clone.clone_from(array);
		CHECK(mapped == before + !VCC_ASAN); /* (ASan's build copies) */
		clone.append(5);
		CHECK(clone.size() == 20001 && clone[size_t{19999}] == 20000 && clone.back() == 5);
		const auto &constant = array;
		CHECK(fails_at(constant, 20000) && fails_at(array, 20000) && !fails_at(array, 19999));
		array.clone_from(array);
		CHECK(array.size() == 20000);
		array.truncate(2);
	}
	CHECK(TestSpace::released_bytes == 2 * sizeof(int));
}

int main(void)
{
	growth_check();
	clone_check();
	moved_check();
	heap_check();
	stable_check();
	CHECK(allocated == released);
	CHECK(mapped - !VCC_ASAN == unmapped && made == closed);
	return check_failures;
}
