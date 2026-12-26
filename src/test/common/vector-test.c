/* Unit test of common/vector.h: a vector against a plain array over random operations, from the heap and from an arena;
 * an element pushed onto its own vector; the capacities; memory that runs out; Owned. */
#include "port/jump.h"
#include "check.h"
#include "common/region.h"
#include "common/vector.h"
#include "port/fd.h"

#ifdef _WIN32
static const char null_device[] = "NUL";
#else
static const char null_device[] = "/dev/null";
#endif

static uint64_t rng = 12345;
static uint64_t next(void) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return rng >> 33; }

enum { MOST = 6000 };

typedef struct { uint64_t a; uint32_t b; } pair;
static bool operator==(const pair &x, const pair &y) { return x.a == y.a && x.b == y.b; }

static uint32_t made(uint64_t from, uint32_t *) { return (uint32_t)from; }
static uint8_t made(uint64_t from, uint8_t *) { return (uint8_t)from; }
static pair made(uint64_t from, pair *) { return pair{from, (uint32_t)(from * 7)}; }

template <typename Vector> static void vector_test(Vector v)
{
	typedef typename Vector::value_type T;
	static T model[2 * MOST];
	const Vector &constant = v;
	uint32_t n = 0;

	CHECK(v.empty() && !v.size() && !v.capacity() && v.begin() == v.end());
	for (int k = 0; k < 40000; k++) {
		T x = made(next(), (T *)0);
		uint32_t at = n ? (uint32_t)(next() % n) : 0;

		switch (next() % 16) {
		case 0:
			if (n) { v.pop_back(); n--; }
			break;
		case 1: {
			T *place = v.insert(v.begin() + at, x);

			CHECK(place == v.begin() + at && *place == x);
			memmove(model + at + 1, model + at, (n - at) * sizeof(T));
			model[at] = x, n++;
			break;
		}
		case 2:
			if (!n) break;
			CHECK(v.erase(v.begin() + at) == v.begin() + at);
			n--;
			memmove(model + at, model + at + 1, (n - at) * sizeof(T));
			break;
		case 3: {
			T *first = v.extend(3);

			for (int i = 0; i < 3; i++) first[i] = model[n++] = x;
			break;
		}
		case 4: {
			uint32_t to = n + (uint32_t)(next() % 5);

			v.resize(to, x);
			while (n < to) model[n++] = x;
			break;
		}
		case 5: {
			T some[3] = {x, x, x};
			struct { T *b, *e; T *begin() const { return b; } T *end() const { return e; } } range = {some, some + at % 4};

			v.append_range(range);
			for (uint32_t i = 0; i < at % 4; i++) model[n++] = x;
			break;
		}
		case 6:
			if (next() % 64) break;
			v.clear(), n = 0;
			break;
		case 7:
			if (next() % 64) break;
			v.assign(9, x);
			for (n = 0; n < 9; n++) model[n] = x;
			break;
		case 8:	/* an element of its own, which growing moves */
			if (!n) break;
			v.push_back(v[at]);
			model[n] = model[at], n++;
			break;
		case 9: {
			T &back = v.emplace_back();

			CHECK(&back == &v.back() && back == T{});
			model[n++] = T{};
			break;
		}
		default:
			v.push_back(x);
			model[n++] = x;
		}
		CHECK(v.size() == n && v.capacity() >= n && v.empty() == !n && constant.end() - constant.begin() == n);
		if (n) CHECK(v.front() == model[0] && constant.back() == model[n - 1] && constant[at % n] == model[at % n]);
		if (n > MOST) {
			v.resize(100), n = 100;
			CHECK(v.capacity() > MOST);
		}
		if (k % 997 == 0)
			for (uint32_t i = 0; i < n; i++) CHECK(v[i] == model[i]);
	}
	v.release();
	CHECK(v.empty() && !v.capacity() && !v.data());
}

int main(void)
{
	static unsigned char pool[1 << 22];
	common::Region region = {};
	jmp_buf jb;

	vector_test(common::vector<uint32_t>());
	vector_test(common::vector<uint8_t>());
	vector_test(common::vector<pair>());
	common::region_init(&region, pool, sizeof pool, "full");
	vector_test(common::vector<uint32_t, common::RegionAllocator>(common::RegionAllocator{&region}));
	CHECK(region.used > 0);

	{	/* the capacities: from 8, doubling */
		common::Owned<common::vector<int>> v;

		v.push_back(1);
		CHECK(v.capacity() == 8);
		for (int i = 0; i < 8; i++) v.push_back(i);
		CHECK(v.capacity() == 16);
		v.reserve(100);
		CHECK(v.capacity() == 128 && v.size() == 9 && v[8] == 7);
		v.resize_for_overwrite(200);
		CHECK(v.capacity() == 256 && v.size() == 200 && v[8] == 7);

		common::Owned<common::vector<int>> taken = static_cast<common::Owned<common::vector<int>> &&>(v);
		CHECK(v.empty() && !v.data() && taken.size() == 200);
	}
	{	/* std::erase */
		common::Owned<common::vector<int>> v;

		for (int i = 0; i < 30; i++) v.push_back(i % 3);
		CHECK(common::erase(v, 1) == 10 && v.size() == 20);
		for (int x : v) CHECK(x != 1);
		CHECK(common::erase(v, 1) == 0);
	}
	{	/* the first few in the vector itself, then on the heap */
		common::Owned<common::vector<uint32_t, common::InlineAllocator<64>>> v;
		const auto *self = reinterpret_cast<const char *>(&v);

		for (uint32_t i = 0; i < 100; i++) {
			v.push_back(i);
			const auto *p = reinterpret_cast<const char *>(v.data());
			CHECK((p >= self && p < self + sizeof v) == (v.capacity() <= 16));
		}
		for (uint32_t i = 0; i < 100; i++) CHECK(v[i] == i);
	}

	/* more elements than an index counts, and more bytes than an address: the job fails, the vector is as it was */
	common::vector<uint64_t> wide = {};
	wide.push_back(7);
	common::job_fail_fd = port::file_open(null_device, 1);
	common::job_jb = &jb;
	if (!VSETJMP(jb)) {
		wide.reserve((size_t)1 << 32);
		CHECK(!"2^32 elements were reserved");
	}
	if (!VSETJMP(jb)) {
		wide.reserve(SIZE_MAX / 4);
		CHECK(!"an overflowing size was reserved");
	}
	common::job_jb = NULL;
	CHECK(wide.size() == 1 && wide[0] == 7);
	wide.release();
	return check_failures;
}
