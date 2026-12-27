/* A constant offset from a symbol reached without the GOT is part of the symbol's address:
 * leaq g+16(%rip), as clang.  It was a second leaq, for each vtable pointer a constructor writes
 * (arch/x64/vir/operators.cpp, symbols_offset).  A symbol of another module comes from the GOT,
 * where its offset is an addition; an offset past 16 MB stays one too, and so does a variable's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: inside: leaq\tlocal\+12\(%rip\), %rax
 * TEXT: before_the_end: leaq\tlocal\+396\(%rip\), %rax
 * NO-TEXT: inside: leaq\t12\(
 * TEXT: stored: leaq\t_ZTV1V\+16\(%rip\)
 * NO-TEXT: stored: leaq\t16\(
 * TEXT: through_got: other@GOTPCREL
 * NO-TEXT: through_got: other\+
 * TEXT: far: leaq\tlarge\(%rip\)
 * NO-TEXT: far: large\+
 * NO-TEXT: variable: local\+
 */
void *operator new(__SIZE_TYPE__, void *p) noexcept { return p; }
extern "C" {
__attribute__((visibility("hidden"))) extern int local[100];
__attribute__((visibility("hidden"))) extern char large[1 << 26];
extern int other[];
struct V { virtual void f() {} int x; };

int *inside() { return local + 3; }
int *before_the_end() { return local + 99; }
void stored(void *p) { new (p) V; }
int *through_got() { return other + 3; }
char *far() { return large + (1 << 25); }
int *variable(long i) { return local + i; }
}
