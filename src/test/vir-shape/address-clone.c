// address-clone (x86-64): a pointer plus a constant that a store and a
// return both use is added again in front of the store, so it folds into
// the store's displacement.
// ROW: address-clone
// TARGETS: x64
// COUNT: foo: = ptradd v0, 4: 2
int *foo(int *x, int b)
{
    *(x++) = 55;
    if (b)
        *(x++) = b;
    return x;
}
