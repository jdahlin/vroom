// A load of a constant table at a known place is its value, a function's address too, so the call
// through it is direct.
// ROW: simplify
// FLAGS: -fvir-cxx=only
// LEVEL: -O1
// STAGE: simplify
// CHECK-NOT: _Z6numberv: load
// CHECK: _Z6numberv: ret 7
// CHECK-NOT: _Z7throughi: load
// COUNT: _Z8writablev: load.*: 1
static const int table[4] = {3, 5, 7, 9};
int number()
{
    return table[2];
}
static int one(int x)
{
    return x + 1;
}
static int (*const functions[2])(int) = {one, one};
int through(int x)
{
    return functions[1](x);
}
int plain[2] = {1, 2};
int writable()
{
    return plain[1];
}
