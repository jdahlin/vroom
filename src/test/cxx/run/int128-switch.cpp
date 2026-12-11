// [ext.gnu] a switch on __int128 and unsigned __int128 (gcc's pr122943):
// each case compared with both words of the condition, so a value whose
// low word matches a case but whose high word does not goes to default.
#include <stdio.h>

__attribute__((noinline)) int small(__int128 v)
{
    switch (v) {
    case 0:
        return 1;
    case 1:
        return 2;
    case -1:
        return 3;
    case 2:
        return 4;
    default:
        return 0;
    }
}

__attribute__((noinline)) int unsigned_small(unsigned __int128 v)
{
    switch (v) {
    case 0:
        return 8;
    case 7:
        return 31;
    default:
        return 1;
    }
}

int main()
{
    __int128 high = static_cast<__int128>(1) << 64;
    int got[] = {small(0),
                 small(1),
                 small(-1),
                 small(2),
                 small(3),
                 small(high),
                 small(high + 1),
                 small(high - 1),
                 small(-high - 1),
                 unsigned_small(0),
                 unsigned_small(7),
                 unsigned_small(static_cast<unsigned __int128>(high) + 7),
                 unsigned_small(static_cast<unsigned __int128>(-1))};
    for (int g : got)
        printf("%d ", g);
    printf("\n");
    return 0;
}
