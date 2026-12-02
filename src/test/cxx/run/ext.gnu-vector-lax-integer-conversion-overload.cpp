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
int main() { m128i v = {1, 2}; return f(v) == 1 && g(v) == 3 ? 0 : 1; }
