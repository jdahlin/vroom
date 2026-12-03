/* Packed boolean vectors of more lanes by value (arm64, as clang): an
   argument of up to 4 bytes in a general register, of 8 or 16 bytes in a
   v register, of 64 or 128 lanes a register or stack slot per lane; a
   result of 16 lanes in q0 a byte each, of other counts past 8 through x8.
   Lanes read and written through v[i] (a bit-field lvalue). */
#define DECL(N) \
 typedef _Bool B##N __attribute__((ext_vector_type(N))); \
 B##N flip##N(B##N, int); \
 unsigned sum##N(int, B##N, int); \
 B##N make##N(unsigned);
DECL(5) DECL(6) DECL(7) DECL(9) DECL(16) DECL(17) DECL(32) DECL(40) DECL(63) DECL(64) DECL(100)
DECL(128)
