/* -g: no inlined-subroutine entry for a nodebug function or what is inlined into it.
 *
 * Why: clang's intrinsic wrappers are nodebug, and with entries of their own a profile
 * listed _mm256_add_epi16 where clang's counts the caller.  Only kept's call (line 14) is
 * described: the entry's name is in the string table once, nod's, outer's and inner's not.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -g
 * MATCH: f: \.asciz\t"kept"
 * NO-MATCH: f: \.asciz\t"(nod|outer|inner)"
 */
#define NODEBUG __attribute__((__always_inline__, __nodebug__))
static inline __attribute__((__always_inline__)) int inner(int x) { return x / 7; }
static inline __attribute__((__always_inline__)) int kept(int x) { return x / 5; }
static inline NODEBUG int nod(int x) { return x / 3; }
static inline NODEBUG int outer(int x) { return inner(x) + 1; }
int f(int a, int b, int c) { return nod(a) + kept(b) + outer(c); }
