/* Windows x64's LLP64 scalar and pointer model. The same rules apply to the
   MSVC ABI and MinGW; long double is intentionally tested separately. */
template <class A, class B> struct Same { static constexpr bool value = false; };
template <class A> struct Same<A, A> { static constexpr bool value = true; };
static_assert(sizeof(char) == 1 && sizeof(short) == 2 && sizeof(int) == 4);
static_assert(sizeof(long) == 4 && sizeof(long long) == 8);
static_assert(sizeof(wchar_t) == 2 && (wchar_t)-1 > 0);
static_assert(sizeof(void *) == 8 && alignof(void *) == 8);
static_assert(sizeof(decltype(nullptr)) == 8);
static_assert(Same<decltype(sizeof(0)), unsigned long long>::value);
static_assert(Same<decltype((int *)0 - (int *)0), long long>::value);
#if !defined(_MSC_VER)
static_assert(sizeof(__builtin_va_list) == 8);
static_assert(sizeof(long double) == 16); /* MinGW x87 */
#else
#if _MSC_VER != 1952
#error unexpected MSVC compatibility version
#endif
#if defined(__clang__) && (__LDBL_MANT_DIG__ != 53 || __SIZEOF_LONG_DOUBLE__ != 8)
#error incorrect MSVC long double predefines
#endif
static_assert(sizeof(long double) == 8);  /* MSVC binary64 */
static_assert(1.0L + 0x1p-53L == 1.0L);
static_assert(3.0L - 0.5L == 2.5L && 1.25L * 2.0L == 2.5L);
static_assert(5.0L / 2.0L == 2.5L);
#endif
struct ScalarLayout { long l; wchar_t w; void *p; };
#if !defined(_MSC_VER)
/* (MinGW's C++ ABI takes the standard's attribute; Microsoft's has its own, layout-ms) */
struct Nothing {};
struct Overlaps { int x; [[no_unique_address]] Nothing nothing; };
static_assert(sizeof(Overlaps) == 4 && __builtin_offsetof(Overlaps, nothing) == 0);
static_assert(Same<decltype(__builtin_offsetof(ScalarLayout, p)), unsigned long long>::value);
static_assert(Same<decltype(__array_rank(int[3])), unsigned long long>::value);
static_assert(Same<decltype(__array_extent(int[3], 0)), unsigned long long>::value);
#endif
void *operator new(decltype(sizeof(0)));
long double operator ""_win64(const char *, decltype(sizeof(0)));
static_assert(sizeof(ScalarLayout) == 16 && alignof(ScalarLayout) == 8);

int captured_value(int x) { auto f = [x] { return x; }; return f(); }
