//% flags --target=x86_64-pc-windows-msvc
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
char is_signed[(enum plain)-1 < 0 && (enum big)-1 < 0 ? 1 : -1];
