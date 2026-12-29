// The slots of two inlined copies of one function are at the same place of the frame: no copy
// runs while the other does.
// Why: v++ built by itself took 2.7 times the stack that clang's v++ took, and a program 1000
// instantiations deep did not compile (cxx-run/instantiation-depth-1000): each copy of a
// function whose object's address went on had a place of its own.
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only
// COUNT: twice: slot \$[0-9]+ size 512 align [0-9]+ hint 0: 2
void fill(long *);
static inline long filled(long x)
{
    long held[64];
    fill(held);
    return held[x];
}
extern "C" long twice(long x)
{
    return filled(x) + filled(x + 1);
}
