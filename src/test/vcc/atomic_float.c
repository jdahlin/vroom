/*% xfail when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* The atomic builtins add, subtract and compare floating-point numbers; a NaN gives way to the other number, as in
   fmax and fmin; the pointer is evaluated once */
#define NAN_ __builtin_nan("")
float f = 1.5f; double d = 8; _Atomic float af = 3; _Atomic double ad = 4; _Float16 h = 2; unsigned char b; _Bool bo; int calls; float *fp(void){ calls++; return &f; }
int main(void){
 if (__atomic_fetch_add(fp(), 2, 5) != 1.5f || f != 3.5f || calls != 1) return 1;
 if (__atomic_sub_fetch(&f, 0.5f, 0) != 3 || f != 3) return 2;
 if (__atomic_fetch_max(&f, NAN_, 5) != 3 || f != 3) return 3;
 f = NAN_; __atomic_fetch_max(&f, 7, 5); if (f != 7) return 4;
 if (__atomic_min_fetch(&f, 2, 5) != 2 || f != 2) return 5;
 f = NAN_; if (__atomic_fetch_min(&f, 1, 5) == 0 || f != 1) return 6;
 if (__c11_atomic_fetch_add(&ad, 0.25, 5) != 4 || ad != 4.25) return 7;
 if (__c11_atomic_fetch_sub(&af, 1, 0) != 3 || af != 2) return 8;
 if (__c11_atomic_fetch_max(&af, 9, 5) != 2 || af != 9) return 9;
 if (__atomic_fetch_add(&h, 1, 5) != 2 || h != 3) return 10;
 if (__atomic_test_and_set(&b, 5) || !__atomic_test_and_set(&b, 5)) return 13;
 if (__atomic_fetch_max(&bo, 1, 5) || !bo) return 14;
 return 0; }
