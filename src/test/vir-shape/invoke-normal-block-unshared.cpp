// An invoke's normal block has the invoke as its only predecessor (SPEC-vir.md
// verifier rule E2).  place() makes a label placed at an empty block that
// block (a run of case labels is one switch target), and a label placed
// right after an invoke's normal label became the normal block, which the
// join of the if/else chain then also reached.
// ROW: none
// TARGETS: x64 a64
// FLAGS: -fvir-cxx=only -fexceptions
// CHECK: _Z3runPii: invoke
struct D {
    int *where;
    ~D();
};
void maybe(int);
void run(int *where, int k)
{
    D d{where};
    if (k == 0)
        maybe(0);
    else if (k == 1)
        maybe(1);
    else
        maybe(2);
    maybe(-1);
}
