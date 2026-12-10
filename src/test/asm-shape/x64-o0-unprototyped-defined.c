/* An unprototyped call of a function this unit defines (later, K&R) sets no %al: the definition
 * is not variadic, as clang.  A callee only declared keeps the count of vector registers.
 *
 * Why: llvm-test-suite Dhrystone (Proc0 calls Proc4(), Proc5(), defined after it).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -std=gnu89 -Wno-deprecated-non-prototype
 * NO-TEXT: f: \tmovq\t\$0, %rax\n\tcallq\tp
 * TEXT: f: \tmovq\t\$1, %rax\n\tcallq\ts
 */
void p();
void s();
void f(void)
{
    p();
    s(1.5);
}
void p() {}
