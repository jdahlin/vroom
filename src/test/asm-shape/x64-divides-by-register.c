/* A division takes its divisor from the register it is in.
 *
 * Why: it was copied to r11 in front of every idiv, an instruction in each round of a loop
 * (Adobe-C++/simple_types_loop_invariant), though only a divisor in edx has to move.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: quotients: idivl
 * NO-TEXT: quotients: %r11
 */
int quotients(const int *x, long n, int a, int b)
{
    int sum = 0;

    for (long i = 0; i < n; i++)
        sum += x[i] / a / b;
    return sum;
}
