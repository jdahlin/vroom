// -O1 (x86-64): a[n], a[n+1] and a[n+2] share one sign extension and one scaled index (a[n] keeps its own: not a sum); each
// load has its own displacement (address-clone shares the indexed part across the sums, not only
// across the accesses of one sum).  Before: three.
// ROW: address-clone
// TARGETS: x64
// LEVEL: -O1
// STAGE: address-clone
// COUNT: sum: ext.*: 2
void sum(int *r, const int *a, int n)
{
    *r += a[n];
    *r += a[n + 1];
    *r += a[n + 2];
}
