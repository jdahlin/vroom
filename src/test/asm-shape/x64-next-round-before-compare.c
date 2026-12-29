/* The moves that ready the registers for a loop's next round come before its compare, and the
 * branch goes back to the loop's start.
 *
 * Why: they were a block of their own with a jump, which the branch left the loop over: a jump a
 * round (Misc/whetstone's modules 2 and 3).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: rounds: jmp
 * COUNT: rounds: \tj: 1
 * NO-TEXT: rounds: xorps\t[^%]
 */
void rounds(double *e, double t, int n)
{
    double a = e[0], b = e[1], c = e[2], d = e[3];
    int i = 0;
    do {
        a = (a + b + c - d) * t;
        b = (a + b - c + d) * t;
        c = (a - b + c + d) * t;
        d = (-a + b + c + d) * t;
    } while (++i < n);
    e[0] = a;
    e[1] = b;
    e[2] = c;
    e[3] = d;
}
