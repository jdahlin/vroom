// && and || as an if's or a loop's condition branch on each operand; temporaries made in
// either operand are destroyed at the end of the full-expression, before the branch taken,
// and only those that were made ([expr.log.and], [expr.log.or], [class.temporary]/4).
#include <stdio.h>

static int order[64], count;

struct T {
    int id;
    explicit T(int i) : id(i) { order[count++] = i; }
    ~T() { order[count++] = -id; }
    bool ok() const { return id % 2 == 1; }
};

static int plain(int j, int ir, const double *ra)
{
    if (j < ir && ra[j] < ra[j + 1])
        j++;
    if (j > 5 || ra[0] > 1)
        j += 10;
    return j;
}

int main()
{
    const double ra[] = {0.5, 2.0, 1.0};
    int bad = 0;
    if (plain(0, 2, ra) != 1 || plain(1, 2, ra) != 1 || plain(6, 2, ra) != 16)
        bad |= 1;
    int taken = 0;
    if (T(1).ok() && T(3).ok()) /* both made, destroyed before the body */
        taken = count;
    if (taken != 4 || order[0] != 1 || order[1] != 3 || order[2] != -3 || order[3] != -1)
        bad |= 2;
    count = 0;
    if (T(2).ok() && T(5).ok()) /* the second never made */
        bad |= 4;
    if (count != 2 || order[0] != 2 || order[1] != -2)
        bad |= 8;
    count = 0;
    int loops = 0;
    while (loops < 3 && (T(7).ok() || T(9).ok()))
        loops++;
    if (loops != 3 || count != 6)
        bad |= 16;
    printf("%d\n", bad);
    return bad;
}
