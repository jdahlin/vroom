/* Packed boolean vectors by value (arm64, as clang): an argument of up to
   8 bytes as its bits in a general register; a result of 2, 4 or 8 lanes in
   d0 a lane per 8/n bytes, of 3 lanes in x0-x2, others through x8 or v0. */
#define DECL(N) \
 typedef _Bool B##N __attribute__((ext_vector_type(N))); \
 B##N flip##N(B##N, int); \
 unsigned bits##N(int, B##N); \
 B##N make##N(unsigned);
DECL(2) DECL(3) DECL(4) DECL(5) DECL(8) DECL(9) DECL(16)
