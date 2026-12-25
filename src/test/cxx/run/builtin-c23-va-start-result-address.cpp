/* [ext:gnu_library_builtins] __builtin_c23_va_start, and __builtin_vcc_result_address: the hidden result pointer of a result in memory */
extern "C" int printf(const char*,...);
struct Big { long a[6]; };
__attribute__((noinline)) Big mk(long x){ Big b = {{x}}; if (__builtin_vcc_result_address() == 0) return {}; b.a[1] = (long)(__builtin_vcc_result_address() != 0); return b; }
long sum(int n, ...){ __builtin_va_list ap; __builtin_c23_va_start(ap, n); long t=0; for(int i=0;i<n;i++) t+=__builtin_va_arg(ap,int); __builtin_va_end(ap); return t; }
int main(){ Big b = mk(7); printf("%ld %ld %ld\n", b.a[0], b.a[1], sum(3,1,2,3)); }
