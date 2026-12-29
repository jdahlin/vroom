/* A value that several ways store before their calls is stored once, where they part, if that runs no more often than
 * they do together (vir/register-allocation.cpp, alloc_stores_hoist).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * COUNT: ways: movsd\t%xmm\d+, \d*\(%rsp\): 1
 */
void one(int);
void two(int);
void three(int);
extern "C" double ways(double *p, int k)
{
    double d = p[0] * p[1];
    switch (k) {
    case 1:
        one(k);
        break;
    case 2:
        two(k + 1);
        break;
    default:
        three(k + 7);
    }
    return d + p[2];
}
