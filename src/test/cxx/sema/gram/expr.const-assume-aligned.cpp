// __builtin_assume_aligned of a null pointer is a constant expression, of an
// alignment that is no power of 2 none.
constexpr int *p = 0;
constexpr void *a = __builtin_assume_aligned(p, 16);
constexpr void *b = __builtin_assume_aligned(p, 3); /*% error */
