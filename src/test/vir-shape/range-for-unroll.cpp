// unroll: a range-for over an array has a constant number of rounds, though it counts by a pointer.
// Why: the unroller asked for an integer counter from a constant, so the C++ loop over four
// elements stayed a loop and its array stayed in memory; clang returns the sum as a constant.
// ROW: unroll
// LEVEL: -O1
// STAGE: promote-again
// COUNT: sum: load: 0
// CHECK-NOT: sum: slot $
// COUNT: member: load: 4
// COUNT: member: brif: 0
// COUNT: global: brif: 0
struct Four {
    int v[4];
    int other;
};
extern int table[3];
extern "C" {
int sum(int x)
{
    int a[4] = {x, 2, 3, x};
    int s = 0;
    for (int e : a)
        s += e;
    return s;
}
int member(const Four *p)
{
    int s = 0;
    for (int e : p->v)
        s += e;
    return s;
}
int global()
{
    int s = 0;
    for (int e : table)
        s += e;
    return s;
}
}
