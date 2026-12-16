// delete-loops: -fno-finite-loops keeps a loop not proven to end.
// ROW: delete-loops
// STAGE: delete-loops
// FLAGS: -fno-finite-loops
// CHECK-NOT: proven: brif
// CHECK: unproven: brif
void proven(int n)
{
    for (int i = 0; i < n; ++i)
        ;
}
void unproven(unsigned i, unsigned n)
{
    while (i != n)
        i += 4;
}
