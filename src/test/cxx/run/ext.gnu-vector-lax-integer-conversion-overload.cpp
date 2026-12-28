//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* [ext:gnu_vector_size], [over.ics.scs]: clang's lax vector conversions
   in overload resolution: integer vectors of the same size convert (a
   Conversion), a __bf16 or floating vector does not; the candidates are
   decided (Highway's BitCastToInteger overloads and their callers) */
typedef long long m128i __attribute__((vector_size(16)));
typedef __bf16 m128bh __attribute__((vector_size(16)));
typedef short m128s __attribute__((vector_size(16)));
int f(m128i) { return 1; }
int f(m128bh) { return 2; }
int g(m128s) { return 3; }
int g(float) { return 4; }
typedef float v4f __attribute__((vector_size(16)));
typedef float v8f __attribute__((vector_size(32)));
typedef float v4f_u __attribute__((vector_size(16), aligned(1)));
int h(v4f) { return 5; }
int h(v8f) { return 6; }
int k(v4f_u) { return 7; }
int main() {
  v4f q = {1, 2, 3, 4};
  if (h(q) != 5 || k(q) != 7) return 2; m128i v = {1, 2}; return f(v) == 1 && g(v) == 3 ? 0 : 1; }
