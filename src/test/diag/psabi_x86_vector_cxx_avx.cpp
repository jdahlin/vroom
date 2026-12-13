/* diag-mode: -c */
/* diag-flags: --target=x86_64-linux-gnu -std=c++17 -mavx -mno-avx512f */
/* -Wpsabi: with AVX a 32-byte argument is fine and must not hide the
   64-byte one after it. */
typedef int v8 __attribute__((vector_size(32)));
typedef int v16 __attribute__((vector_size(64)));

void sink(v8, v16);
void quiet_and_loud(v8 *p, v16 *q) { sink(*p, *q); }
void only_avx(v8);
void quiet(v8 *p) { only_avx(*p); }
