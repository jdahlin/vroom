/* _BitInt wider than 128 bits (x86-64 System V: in memory, by value on the
   stack, results through a hidden pointer; clang refuses them on arm64) */
#define DECL(N) \
 typedef _BitInt(N) S##N; \
 typedef unsigned _BitInt(N) U##N; \
 S##N add##N(S##N, S##N); \
 U##N xorn##N(int, U##N, long, U##N); \
 int less##N(S##N, S##N); \
 U##N widen##N(long); \
 long narrow##N(S##N); \
 S##N call##N(S##N);
DECL(129) DECL(192) DECL(200) DECL(255) DECL(256) DECL(511)
