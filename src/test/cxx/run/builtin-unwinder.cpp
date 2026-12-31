/* cxx-run-requires: cpu=x86_64 */
/* the unwinder's builtins, and those that are a constant or their argument */
int function() { return 1; }
static void *const start = __builtin_function_start(function);
/* ... of a function named any way; a constant */
struct Named {
	int plain() { return 1; }
	virtual int dynamic() { return 2; }
	static int alone() { return 3; }
	template<class T> int of(T) { return 4; }
};
constexpr void *by_address = __builtin_function_start(&function);
constexpr void *member = __builtin_function_start(&Named::plain);
constexpr void *dynamic = __builtin_function_start(&Named::dynamic);
constexpr void *alone = __builtin_function_start(&Named::alone);
constexpr void *specialized = __builtin_function_start(&Named::of<int>);
template<class T> constexpr void *of() { return __builtin_function_start(&T::plain); }
static_assert(noexcept(__builtin_function_start(function)));
static_assert(__is_same(decltype(__builtin_dwarf_sp_column()), unsigned));

typedef int Method(Named *);
__attribute__((noinline)) static int called(void *f)
{
	Named object;
	return reinterpret_cast<Method *>(f)(&object);
}

__attribute__((noinline)) static int frame()
{
	void **cfa = static_cast<void **>(__builtin_dwarf_cfa());
	/* the return address is right below it */
	return cfa[-1] != __builtin_return_address(0);
}

__attribute__((noinline)) static int rounding(double a, double b, int mode)
{
	volatile double x = a, y = b;
	volatile float f = 1, third = 3;
	volatile long double l = 1, m = 3;
	__builtin_set_flt_rounds(mode);
	volatile double q = x / y;
	volatile float g = f / third;
	volatile long double e = l / m;
	int now = __builtin_flt_rounds();
	__builtin_set_flt_rounds(1);
	static double at[4];
	static long double wide[4];
	at[mode] = q;
	wide[mode] = e;
	if (mode < 3)
		return now != mode;
	/* toward zero and down agree for 1/3, up is above both */
	return now != mode || at[0] != at[3] || !(at[2] > at[3]) ||
	       wide[0] != wide[3] || !(wide[2] > wide[3]) || !(g < 0.33333334f);
}

__attribute__((noinline)) static int kept(int a, int b, int c, int d, int e)
{
	__builtin_unwind_init();
	__asm__ volatile("" : : : "rbx", "r12");
	return a + b + c + d + e;
}

namespace other
{
template<class T> static T noted(T x) { return __builtin_annotation(x, "in a template"); }
struct Class {
	int member() { return __builtin_annotation(7, "in a class"); }
};
}

int main()
{
	unsigned char sizes[18];
	int x = 3, *p = __builtin_addressof(x), array[2];
	int(*whole)[2] = __builtin_addressof(array);
	__builtin_memset(sizes, 1, 18);
	__builtin_init_dwarf_reg_size_table(sizes);
	int bad = sizes[0] != 8 || sizes[16] != 8 || sizes[17] != 1;
	bad += p != &x || whole != &array || start != reinterpret_cast<void *>(function);
	bad += by_address != start || of<Named>() != member;
	bad += called(member) != 1 || called(dynamic) != 2 || called(alone) != 3;
	bad += called(specialized) != 4;
	bad += __builtin_dwarf_sp_column() != 7;
	bad += __builtin_extend_pointer(p) != (unsigned long long)p;
	bad += __builtin_frob_return_addr(p) != p;
	bad += __builtin_allow_runtime_check("name") != 1;
	bad += __builtin_annotation(x++, "note") != 3 || x != 4;
	(void)__builtin_readsteadycounter();
	bad += other::noted(5L) != 5 || other::Class().member() != 7;
	bad += frame();
	bad += rounding(1, 3, 0) + rounding(1, 3, 1) + rounding(1, 3, 2) +
	       rounding(1, 3, 3);
	bad += kept(1, 2, 3, 4, 5) != 15;
	return bad;
}
