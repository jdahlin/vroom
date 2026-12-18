/* [ext:gnu_local_labels] (GCC manual 6.4) __label__ names labels of a
   block; the same name in two blocks, or in a nested block, is another
   label (macros declare one each).  The parser kept the declaration as
   tokens, and a repeated name was "labels shall not be redeclared". */
#include <stdio.h>

#define FIND(result, n)                                                       \
    ({                                                                        \
        __label__ found, missing;                                             \
        int r = 0;                                                            \
        for (int i = 0; i < 4; i++)                                           \
            if (i == (n))                                                     \
                goto found;                                                   \
        goto missing;                                                         \
    found:                                                                    \
        r = 1;                                                                \
    missing:                                                                  \
        result = r;                                                           \
    })

__attribute__((noinline)) int two(int a, int b)
{
    __label__ done;
    int x, y;
    FIND(x, a);
    FIND(y, b);
    {
        __label__ done;
        if (a == 9)
            goto done;
        x += 10;
    done:;
    }
    if (b == 9)
        goto done;
    y += 100;
done:
    return x * 1000 + y;
}

__attribute__((noinline)) int address(int pick)
{
    __label__ one, two;
    void *table[2] = {&&one, &&two};
    goto *table[pick];
one:
    return 1;
two:
    return 2;
}

int main()
{
    printf("%d %d %d %d %d\n", two(1, 2), two(7, 2), two(1, 9), address(0),
           address(1));
    return 0;
}
