/* [ext:gnu_object_size] __builtin_object_size's operand is not evaluated
   for its effects; one that reads a value they may have changed (&a[i]
   after i = 1) is the unknown size (-1 for types 0 and 1, 0 for 2 and 3),
   as clang */
constexpr int f(int type)
{
    int i = 0;
    char a[10] = {};
    unsigned long n = 0;
    if (type == 0)
        n = __builtin_object_size((i = 1, &a[i]), 0);
    else if (type == 1)
        n = __builtin_object_size((i = 1, &a[i]), 1);
    else if (type == 2)
        n = __builtin_object_size((i = 1, &a[i]), 2);
    else
        n = __builtin_object_size((i++, &a[i]), 3);
    return static_cast<int>(n) + 100 * i;
}
static_assert(f(0) == -1 && f(1) == -1 && f(2) == 0 && f(3) == 0);
constexpr char text[] = "abc";
static_assert(__builtin_object_size(&text[1], 1) == 3);
int main()
{
    volatile int t = 1;
    if (f(t) != -1 || f(t + 1) != 0)
        return 1;
    return 0;
}
