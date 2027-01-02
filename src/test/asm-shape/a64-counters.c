/* A counter of 32 bits that indexes is kept in 64, and what reads its low half reads that register: no
 * copy, no extension in the loop, and the scale in the address, also of a block's first instruction.
 * A constant made in front of a loop is made in the register that keeps it.
 *
 * Why: each of the three cost an instruction a round in llvm-test-suite's Puzzle, queens and spectral-norm.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: sum: \tmov\tx[1-9]\d*, x\d|\tsbfm
 * MATCH: sum: \tldr\tw\d+, \[x0, x\d+, lsl #2\]
 * MATCH: sum: \tsubs\twzr
 * NO-MATCH: fill: \tadd\tx\d+, x\d+, #0\n
 */
int table[512];

int sum(const int *a, int n, int m)
{
    int s = 0;

    for (int i = 0; i < n; i++) {
        s += a[i] * i;
        if (i == m)
            s ^= i;
    }
    return s;
}

int fill(const int *a, int n)
{
    for (int i = 0; i <= n; i++)
        if (a[i])
            table[i] = 1;
    return table[n];
}
