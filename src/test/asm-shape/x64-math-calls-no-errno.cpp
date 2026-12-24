/* -fno-math-errno: sqrt is its instruction and nothing else.
 *
 * Why: the call for a negative argument is there only for errno.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-math-errno
 * MATCH: root: sqrtss
 * NO-MATCH: root: ucomiss|@PLT
 */
extern "C" float sqrtf(float) noexcept;
extern "C" float root(float x)
{
    return sqrtf(x);
}
