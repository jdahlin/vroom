//% flags -fexceptions
/* An exception thrown by a call with arguments on the stack, in a function that has an epilogue
   ahead of that call: the unwind rows behind the epilogue are those of the frame again */
using u = unsigned;

[[gnu::noinline]] static u id(u v)
{
    asm volatile("" : "+r"(v));
    return v;
}
[[gnu::noinline]] static u eight(u a, u b, u c, u d, u e, u f, u g, u h)
{
    asm volatile("");
    if (a == 9)
        throw 7;
    return a + b + c + d + e + f + g + h;
}
[[gnu::noinline]] static u two(u a, u b)
{
    asm volatile("");
    return a * b;
}

[[gnu::noinline]] static u tail_call_ahead(u (*p)(u, u), u a, u b, u c)
{
    u k = id(c);

    if (b == 1)
        return p(a, k);
    u r = eight(a, b, c, k, k + 1, k + 2, k + 3, k + 4);
    return r ^ k;
}

/* two calls with stack arguments behind it, a return ahead */
[[gnu::noinline]] static u return_ahead(u a, u b, u c)
{
    u k = id(c);

    if (__builtin_expect(b == 1, 1))
        return k + a;
    u r = eight(1, b, c, k, k + 1, k + 2, k + 3, k + 4);
    r += eight(a, r, c, k, k + 1, k + 2, k + 3, k + 4);
    return r ^ k;
}

int main()
{
    if (tail_call_ahead(two, 3, 1, 5) != 15 || return_ahead(3, 1, 5) != 8)
        return 1;
    if (tail_call_ahead(two, 1, 2, 3) != (31 ^ 3))
        return 2;
    int caught = 0;
    try {
        tail_call_ahead(two, 9, 2, 3);
    } catch (int x) {
        caught += x;
    }
    try {
        return_ahead(9, 2, 3);
    } catch (int x) {
        caught += x;
    }
    return caught != 14;
}
