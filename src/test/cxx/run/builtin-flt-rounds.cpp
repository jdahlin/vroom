/* [ext:gnu_library_builtins] __builtin_flt_rounds reads the rounding mode: 1 nearest, 3 down, 2 up, 0 toward zero; __c11_atomic_is_lock_free of a size */
/* cxx-run-requires: cpu=x86_64 */
/* cxx-run-requires: os!=windows */
extern "C" int fesetround(int);
enum { FE_DOWNWARD = 0x400, FE_UPWARD = 0x800, FE_TOWARDZERO = 0xc00 };
extern "C" int printf(const char*,...);
int main(){ printf("%d\n", __builtin_flt_rounds()); fesetround(FE_DOWNWARD); printf("%d\n", __builtin_flt_rounds()); fesetround(FE_UPWARD); printf("%d\n", __builtin_flt_rounds()); fesetround(FE_TOWARDZERO); printf("%d\n", __builtin_flt_rounds()); fesetround(0); printf("%d\n", __c11_atomic_is_lock_free(4)); }
