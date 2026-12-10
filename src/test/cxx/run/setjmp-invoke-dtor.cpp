/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang with GCC_except_table and DW.ref symbols */
// A -fexceptions program links glibc, whose setjmp stores the signal mask
// past the first 22 words of the buffer: with src/test/rt's 22-word jmp_buf
// that wrote `destroyed`, placed after env, and Guard looked destroyed twice.
// A longjmp back into the try block runs no cleanup: Guard is destroyed once.
#include <setjmp.h>
#include <stdio.h>
static jmp_buf env;
static int destroyed;
struct Guard {
    int id;
    explicit Guard(int i) : id(i) {}
    ~Guard() { destroyed += id; }
};
__attribute__((noinline)) static void jump(int code) { longjmp(env, code); }
__attribute__((noinline)) static void maybe_throw(int x) {
    if (x < 0)
        throw x;
}
static long run() {
    try {
        Guard g(1);
        int r = setjmp(env);
        if (r == 0) {
            maybe_throw(0);
            jump(2);
        }
        maybe_throw(0);
    } catch (int) {
        return -1;
    }
    return 0;
}
int main() {
    run();
    printf("%d\n", destroyed);
    return destroyed != 1;
}
