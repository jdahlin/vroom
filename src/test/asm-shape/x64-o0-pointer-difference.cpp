/* -O0: the difference of two pointers to an element of a power-of-two size is one arithmetic
 * shift, as clang's exact division ([expr.add]/5: the bytes are a multiple of the size), not
 * a division rounding toward zero (sar, shr, lea, sar); and a function with a landing pad
 * saves no callee-saved register (the unwinder restores them; values live in their slots).
 *
 * Why: llvm-test-suite Shootout-C++ moments: std::vector's size() and capacity(), and
 * __emplace_back_assume_capacity saving rbx and r12-r15 on every push_back.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -fexceptions
 * TEXT: _Z5countPdS_: \tsarq\t\$3, %rax
 * NO-TEXT: _Z5countPdS_: \tshrq\t
 * NO-TEXT: _Z7guardedv: %rbx
 * NO-TEXT: _Z7guardedv: %r12
 */
long count(double *b, double *e) { return e - b; }

struct Guard {
    ~Guard();
};
void work();

void guarded()
{
    Guard g;
    work();
}
