//% skip when=os:windows why=a vector of bool is not passed to a function there yet (#2323)
//% xfail bug=#2323 when=os:emscripten
/* the loads and stores of the lanes a mask has: no other lane's memory is touched */
typedef bool M4 __attribute__((ext_vector_type(4)));
typedef int V4 __attribute__((ext_vector_type(4)));
typedef double D4 __attribute__((ext_vector_type(4)));
typedef long long L4 __attribute__((ext_vector_type(4)));

static int bad;

static void ints(const V4 v, int a, int b, int c, int d)
{
	bad += v[0] != a || v[1] != b || v[2] != c || v[3] != d;
}

__attribute__((noinline)) static void loads(M4 m, const int *p, V4 at, V4 other)
{
	ints(__builtin_masked_load(m, p, other), 10, -2, 12, -4);
	ints(__builtin_masked_expand_load(m, p, other), 10, -2, 11, -4);
	ints(__builtin_masked_gather(m, at, p, other), 13, -2, 11, -4);
	V4 v = __builtin_masked_load(m, p);
	bad += v[0] != 10 || v[2] != 12;
}

__attribute__((noinline)) static void stores(M4 m, V4 at, V4 value, D4 d)
{
	int to[4] = {1, 2, 3, 4};
	__builtin_masked_store(m, value, to);
	ints((V4){to[0], to[1], to[2], to[3]}, -1, 2, -3, 4);
	int packed[4] = {1, 2, 3, 4};
	__builtin_masked_compress_store(m, value, packed);
	ints((V4){packed[0], packed[1], packed[2], packed[3]}, -1, -3, 3, 4);
	int spread[4] = {1, 2, 3, 4};
	__builtin_masked_scatter(m, at, value, spread);
	ints((V4){spread[0], spread[1], spread[2], spread[3]}, 1, -3, 3, -1);
	double wide[4] = {1, 2, 3, 4};
	__builtin_masked_store(m, d, wide);
	bad += wide[0] != 0.5 || wide[1] != 2 || wide[2] != 2.5 || wide[3] != 4;
	L4 far = {2, 100, 0, 100};
	D4 back = __builtin_masked_gather(m, far, wide, d);
	bad += back[0] != 2.5 || back[1] != 1.5 || back[2] != 0.5 || back[3] != 3.5;
}

template<class M, class T> __attribute__((noinline)) static T first(M m, T *p)
{
	return __builtin_masked_load(m, p)[0];
}

int main()
{
	int from[4] = {10, 11, 12, 13};
	long wide[4] = {5, 6, 7, 8};
	M4 m = {1, 0, 1, 0}, none = {0, 0, 0, 0};
	loads(m, from, (V4){3, 1000000, 1, -1000000}, (V4){-1, -2, -3, -4});
	stores(m, (V4){3, 1000000, 1, -1000000}, (V4){-1, -2, -3, -4},
	       (D4){0.5, 1.5, 2.5, 3.5});
	/* (nothing is read) */
	ints(__builtin_masked_load(none, (int *)0, (V4){1, 2, 3, 4}), 1, 2, 3, 4);
	bad += first(m, from) != 10 || first(m, wide) != 5;
	int once = 0;
	__builtin_masked_store((once++, m), (V4){1, 2, 3, 4}, from);
	return bad || once != 1 || from[0] != 1 || from[1] != 11;
}
