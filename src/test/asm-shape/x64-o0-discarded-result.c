/* -O0: a call whose result is dropped leaves nothing after it, as clang: no movslq %eax, %rcx of
 * an int result, no movq %rax, %rcx of a pointer.  The walker's conversion of the result (ext.4s,
 * i2p) has no use, and -O0's fold-constants removes such conversions (nothing the source
 * computes).
 *
 * Why: llvm-test-suite Dhrystone (Proc0 calls strcpy, Proc4 and Proc5 for their effects).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: f: \tcallq\th@PLT\n\tmovslq\t%eax,
 * NO-TEXT: f: \tcallq\ts@PLT\n\tmovq\t%rax,
 */
int h(void);
char *s(char *, const char *);
void f(char *b)
{
    h();
    s(b, "x");
}
