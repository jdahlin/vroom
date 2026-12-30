/* unit.c: compiled by the old driver and by the library: the same bytes. */
#include "part.h"
#ifdef EXTRA
int extra = EXTRA;
#endif
struct pair {
    int first;
    long second;
};
static const int table[] = {3, 1, 4, 1, 5, 9, 2, 6};
int counter;
const char *built = __DATE__ " " __TIME__;
#ifdef __OPTIMIZE__
int optimized = 1;
#endif
#if __PIC__
int pic_level = __PIC__;
#endif
unsigned short wide[] = {(unsigned short)__SIZEOF_WCHAR_T__, __STDC_HOSTED__};
char sign = (char)-1 < 0;

int sum(const int *from, int count)
{
    int total = 0;
    for (int i = 0; i < count; i++)
        total += from[i] * SCALE;
    return total;
}

double blend(double a, double b)
{
    return a * b + TWICE(a) / 3.0;
}

int choose(int which, struct pair *to)
{
    switch (which) {
    case 0:
        return sum(table, 8);
    case 1:
        return to->first;
    case 2:
        return (int)to->second;
    case 3:
        return counter++;
    case 4:
        return which * 77;
    }
    char local[32];
    for (int i = 0; i < 32; i++)
        local[i] = (char)(which + i);
    return local[which & 31];
}
