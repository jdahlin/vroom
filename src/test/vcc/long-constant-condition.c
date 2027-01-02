/* A constant condition of many parts is folded in time linear in them: C's
   lowering asked each left side twice, 2^64 steps for the first of these. */
int printf(const char *, ...);

#define OR4(e) e || e || e || e
#define OR16(e) OR4(e) || OR4(e) || OR4(e) || OR4(e)
#define AND4(e) e && e && e && e
#define AND16(e) AND4(e) && AND4(e) && AND4(e) && AND4(e)
#define IF4(e) (e) ? 1 : (e) ? 2 : (e) ? 3 : (e) ? 4 :
#define IF16(e) IF4(e) IF4(e) IF4(e) IF4(e)
#define IN4(e) ((((e) ? 0 : 1) ? 0 : 1) ? 0 : 1) ? 0 : 1
#define IN16(e) IN4(IN4(IN4(IN4(e))))

static int calls;
static int called(void) { return ++calls; }

int main(void)
{
    int n = 0;
    if (OR16(1 > 2) || OR16(2 > 3) || OR16(3 > 4) || OR16(4 > 5))
        n += 1;
    if (AND16(1 < 2) && AND16(2 < 3) && AND16(3 < 4) && AND16(4 < 5))
        n += 2;
    n += IF16(1 > 2) IF16(2 > 3) 4;
    n += IN16(IN16(IN16(1 > 2))) ? 100 : 8;
    /* what is not evaluated is not done, and the rest is */
    if (1 || called())
        n += 16;
    if (0 && called())
        n += 1000;
    n += 1 ? 32 : called();
    n += (called(), 1) || 0 ? 64 : 0;
    printf("%d %d\n", n, calls);
    return 0;
}
