#include <stdio.h>
int log_order[8];
int log_count;
void note(int id) { log_order[log_count++] = id; }
void cl_throw(int k) { throw k; }
int through(int);
int nested(int);
int main()
{
    int bad = 0;
    try { through(7); bad |= 1; } catch (int v) { if (v != 7) bad |= 1; }
    if (log_count != 2 || log_order[0] != 2 || log_order[1] != 1) bad |= 2;
    log_count = 0;
    try { nested(9); bad |= 4; } catch (int v) { if (v != 9) bad |= 4; }
    if (log_count != 3 || log_order[0] != 2 || log_order[1] != 1 || log_order[2] != 3) bad |= 8;
    printf("%s %d\n", bad ? "FAIL" : "ok", bad);
    return bad;
}
