/* -O0: !g() zero-extends the comparison once: setne, movzbl, then the xor, not a second
 * movzbl.  A comparison's result is already 0 or 1 in its whole register, so the walker's
 * ext.1u of it is a move.
 *
 * Why: llvm-test-suite Dhrystone (Proc0: BoolGlob = !Func2(...)), and every !x and x == y kept
 * as an int.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: f: \tsetne\t%al\n\tmovzbl\t%al, %eax\n\txorl\t\$1, %eax
 * NO-TEXT: f: \tmovzbl\t%al, %eax\n\tmovzbl\t
 */
int g(void);
int B;
void f(void) { B = !g(); }
