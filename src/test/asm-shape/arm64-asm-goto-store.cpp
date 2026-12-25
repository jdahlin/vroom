/* A store in front of an asm goto stays when the way that falls through overwrites it.
 *
 * Why: the clean-up of the records drops a frame store that a later one in the same block
 * overwrites, and an asm goto did not end the block: the label then read what was there before.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20 -fexceptions
 * MATCH: stored: str\tw\d+, \[sp, #\d+\][^b]+//APP
 */
void may_throw(int);

extern "C" int stored(int a, int b)
{
    int x = a;
    try {
        may_throw(a);
        x = a * b;
        __asm__ goto("b %l0" : : : "memory" : out);
        x = a + b;
    out:
        may_throw(b);
    } catch (int) {
    }
    return x;
}
