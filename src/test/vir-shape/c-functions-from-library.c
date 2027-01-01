// C's functions are made with the library that C++'s are made with (frontend/cplusplus/c/lower/): an index of bytes
// is no product, a parameter that stays what it was is not loaded again, and a block that only jumps on is jumped
// past.  The way out of a loop is its test's first target, so that what the loop goes on with follows the test.
// ROW: none
// STAGE: canon
// WITHOUT: -fvir-c-functions=walker
// CHECK-NOT: byte_at: mul
// COUNT: search: br b\d+: 2
// CHECK: search: icmp.sge
// CHECK: counted: sub v\d+, 1
int byte_at(const unsigned char *s, int at)
{
    return s[at - 1];
}
int search(const int *p, int n, int wanted)
{
    int i;
    for (i = 0; i < n; i++) {
        if (p[i] == wanted)
            continue;
        if (p[i] < 0)
            continue;
        if (p[i] > 100)
            break;
    }
    return i;
}
int counted(unsigned n, int (*next)(void))
{
    int sum = 0;
    while (--n != 0)
        sum += next();
    return sum;
}
