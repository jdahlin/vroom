/* A constant that both ways out of a branch make in the same register is made once, in front of
 * the compare, and the way that did nothing else is gone.
 *
 * Why: the way past a loop made the sum's 0 and jumped over the loop, which made it too.  Half the
 * calls of a recursive fib took that way: 1.09 of clang's cycles at -O1, now 1.00
 * (Shootout/fib2).  The result's 1, added at the end, is no variable either.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * COUNT: fib: xorl\t%ebp, %ebp: 1
 * WITHOUT: fib: jmp
 * TEXT: fib: \txorl\t%ebp, %ebp\n\tcmpq\t\$2, %rbx\n\tjb\t
 * TEXT: fib: \tleaq\t1\(%rbp\), %rax\n
 */
unsigned long fib(unsigned long n)
{
    if (n < 2)
        return 1;
    return fib(n - 2) + fib(n - 1);
}
