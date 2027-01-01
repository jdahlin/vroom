// __builtin_assume_aligned takes two or three arguments, and its offset is a
// size_t: 1.5 is 1.
constexpr void *a = __builtin_assume_aligned(static_cast<int *>(nullptr), 16, 0.5);
constexpr void *b = __builtin_assume_aligned(static_cast<int *>(nullptr), 16, 1.5); /*% error */
constexpr void *c = __builtin_assume_aligned(static_cast<int *>(nullptr), 16, 0, 0); /*% error */
