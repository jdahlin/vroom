/* __builtin_assume, [[assume]] and __builtin_unreachable say what holds: the
 * test behind them is known, also written as `(x & M) == x`, and they leave
 * no code of their own.  A condition that may have an effect is not evaluated.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++23
 * COUNT: _Z7builtinm: and|test|call|ud2: 0
 * COUNT: _Z9attributei: cmp|j|ud2: 0
 * COUNT: _Z11unreachablei: cmp|j|ud2: 0
 * COUNT: _Z7effectsi: call: 0
 */
void bad();
int asked();

unsigned long builtin(unsigned long x)
{
    __builtin_assume((x & ~0xffful) == x);
    if (x & 0xfff)
        bad();
    return x;
}

int attribute(int x)
{
    [[assume(x > 5)]];
    return x > 3;
}

int unreachable(int x)
{
    if (x > 5)
        __builtin_unreachable();
    return x < 9;
}

int effects(int x)
{
    __builtin_assume(asked() == x);
    return x;
}
