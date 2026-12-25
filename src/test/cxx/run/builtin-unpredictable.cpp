/* [impl.clang]: long __builtin_unpredictable(long) is its argument, evaluated once. */
int calls;
[[gnu::noinline]] long next(long value) { calls++; return value; }
[[gnu::noinline]] int pick(int a, int b) { return __builtin_unpredictable(a < b) ? 1 : 2; }
int main()
{
    if (pick(1, 2) != 1 || pick(2, 1) != 2)
        return 1;
    if (__builtin_unpredictable(next(-5)) != -5 || calls != 1)
        return 2;
    if (__builtin_constant_p(__builtin_unpredictable(calls)))
        return 3;
    return 0;
}
