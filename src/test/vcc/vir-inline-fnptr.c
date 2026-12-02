/* Direct calls through (&fn)(...) and constant-propagated function-pointer
   parameters should be recognized as direct calls and eligible for inlining. */

static inline void add_one(int *dst, const int *src)
{
    *dst += *src + 1;
}

static inline void apply_fn(void (*fn)(int *, const int *), int *dst,
                            const int *src)
{
    fn(dst, src);
}

int main(void)
{
    int a = 10, b = 5;
    (&add_one)(&a, &b);
    if (a != 16)
        return 1;
    apply_fn(&add_one, &a, &b);
    if (a != 22)
        return 2;
    apply_fn(add_one, &a, &b);
    if (a != 28)
        return 3;
    return 0;
}
