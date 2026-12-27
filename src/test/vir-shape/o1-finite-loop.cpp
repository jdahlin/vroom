// A C++ loop without effects is taken to end ([intro.progress]/1) and goes, whether its counter
// provably meets the bound or not: a std::vector destroying its ints walks back over them.
// `while (true);` stays, as clang's.
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only
// CHECK-NOT: _Z7destroyPiS_: brif
// CHECK: _Z5endlev: br b
int *destroy(int *first, int *last)
{
    while (last != first)
        --last;
    return first;
}
void endle()
{
    while (true)
        ;
}
