// delete-loops: C99 does not let a loop be taken to end, so only one proven to goes (and
// -fno-finite-loops says the same of any C).
// ROW: delete-loops
// STAGE: delete-loops
// FLAGS: -std=gnu99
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
