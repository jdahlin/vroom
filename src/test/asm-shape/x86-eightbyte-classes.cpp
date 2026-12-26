/* Records of 16 bytes whose eightbytes hold no named member, or hold a long double beside an
 * integer, on x86-64 System V, as in clang: the first eightbyte takes no register,
 * the union two general ones.
 *
 * Why: the second eightbyte was read from the first one's place on the stack, and the union was
 * in memory.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: after_padding: movl\s+%esi, %eax
 * TEXT: after_padded_double: movl\s+%edi, %eax
 * TEXT: padded_on_stack: 16\(%rsp\), %rax
 * TEXT: returned: movq\s+%rdi, %rax
 * NO-TEXT: returned: %rdx
 * TEXT: after_words: movl\s+%edx, %eax
 * TEXT: second_word: movq\s+%rsi, %rax
 * TEXT: after_int128: movl\s+%edx, %eax
 */
extern "C" {
struct padded { int : 5; long a; };
struct padded_double { int : 5; double a; };
union words { long double a; long b[2]; };
union int128 { long double a; __int128 b; };
int after_padding(struct padded x, int k) { return k; }
int after_padded_double(struct padded_double x, int k) { return k; }
long padded_on_stack(int a, int b, int c, int d, int e, int f, struct padded x) { return x.a; }
struct padded returned(long a) { struct padded x; x.a = a; return x; }
int after_words(union words x, int k) { return k; }
long second_word(union words x) { return x.b[1]; }
int after_int128(union int128 x, int k) { return k; }
}
