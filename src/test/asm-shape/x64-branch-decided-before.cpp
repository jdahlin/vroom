/* A condition tested twice is tested once: what stands between is made for each side, and each goes
 * on to its own side of the second test (vir/pass/thread-branches.cpp).  With the second test left
 * in, a loop that keeps such a flag (Skia's aaa_fill_path) ran every test of it twice.
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * MATCH: twice: testl
 * NO-MATCH: twice: testl[\s\S]*testl
 */
extern "C" void left(int);
extern "C" void right(int);
extern "C" int twice(int c, int x, int y)
{
    int v = y;
    if (c)
        v = x * 3;
    const int middle = v + y;
    if (c)
        left(middle);
    else
        right(middle);
    return middle;
}
