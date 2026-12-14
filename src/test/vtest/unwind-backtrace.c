/* vtest: ok 0 */
/* _Unwind_Backtrace visits the function it is called from, its callers up to
 * main, and ends. */
#include <unwind.h>

struct seen {
    int count;
    void *start[16];
};

static _Unwind_Reason_Code visit(struct _Unwind_Context *c, void *p)
{
    struct seen *s = p;

    if (s->count < 16)
        s->start[s->count] = _Unwind_FindEnclosingFunction((void *)_Unwind_GetIP(c));
    s->count++;
    return _URC_NO_REASON;
}

__attribute__((noinline)) static int level3(struct seen *s)
{
    _Unwind_Backtrace(visit, s);
    return s->count;
}

__attribute__((noinline)) static int level2(struct seen *s)
{
    return level3(s) + 1;
}

__attribute__((noinline)) static int level1(struct seen *s)
{
    return level2(s) + 1;
}

int main(void)
{
    struct seen s = {0};
    int found3 = 0, found2 = 0, found1 = 0, found_main = 0;

    level1(&s);
    for (int i = 0; i < s.count && i < 16; i++) {
        found3 |= s.start[i] == (void *)level3;
        found2 |= s.start[i] == (void *)level2;
        found1 |= s.start[i] == (void *)level1;
        found_main |= s.start[i] == (void *)main;
    }
    if (found3 && found2 && found1 && found_main)
        return 0;
    return 1;
}
