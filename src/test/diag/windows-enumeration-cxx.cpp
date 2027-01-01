//% flags --target=x86_64-pc-windows-msvc -std=c++20
/* #2269: an enumeration without a type of its own is int in Microsoft's ABI,
   whatever its values, which are cut to int; also a packed one.  Nothing is
   said of it, as by clang. */
enum big { G = 0x100000005, H };
enum small { M = -0x100000001, N };
enum top { T = 0x7fffffff, U };
enum plain { P };
enum __attribute__((packed)) packed { Q };
char sizes[sizeof(enum big) == 4 && sizeof(enum small) == 4 &&
           sizeof(enum packed) == 4 && sizeof(G) == 4 ? 1 : -1];
char values[G == 5 && H == 6 && M == -1 && N == 0 && U == -0x7fffffff - 1 ? 1 : -1];
static_assert(__is_same(__underlying_type(big), int));
template <class T> struct Of { enum inner { V = sizeof(T) * 0x80000000 }; };
static_assert(sizeof(Of<int>::inner) == 4 && Of<int>::V == 0);
enum wide : long long { W = 0x100000005 };
static_assert(sizeof(wide) == 8 && W == 0x100000005);
