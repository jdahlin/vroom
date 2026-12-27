/* [ext:clang_builtin_functions] __builtin_elementwise_sqrt of float and double vectors: a square root per lane */
typedef float v4 __attribute__((vector_size(16)));
typedef double v2 __attribute__((vector_size(16)));
extern "C" int printf(const char*,...);
__attribute__((noinline)) v4 f(v4 a){ return __builtin_elementwise_sqrt(a); }
__attribute__((noinline)) v2 g(v2 a){ return __builtin_elementwise_sqrt(a); }
int main(){ v4 r=f((v4){1,4,9,16}); v2 q=g((v2){25,36}); printf("%g %g %g %g %g %g\n",r[0],r[1],r[2],r[3],q[0],q[1]); }
