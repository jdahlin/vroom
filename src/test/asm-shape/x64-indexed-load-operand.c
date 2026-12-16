/* An element read once by an addition is the addition's memory operand, and `p[i + 1]` with a
 * 64-bit i is one displacement: addl 4(%rdi,%rsi,4), %eax, not a load into a register of its
 * own, nor a shift and an lea for the address.
 *
 * Why: llvm-test-suite Adobe-C++/loop_unroll's unrolled integer sum, 3.0 instructions per element
 * at -O1 against clang's 1.75 (the loads were separate movs, the addresses shl + lea).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: sum3: addl\t4\(%rdi,%rsi,4\), %e\w+
 * TEXT: sum3: addl\t8\(%rdi,%rsi,4\), %e\w+
 * NO-TEXT: sum3: shlq
 */
int sum3(const int *p, long i)
{
    return p[i] + p[i + 1] + p[i + 2];
}
