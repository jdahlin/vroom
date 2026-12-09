// a cleanup of a parameter's object, reached by landing pads in several
// branches: the pad reads the value from where it was stored
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: the direct builder names its LSDA and personality reference differently */
/* cxx-run-vflags: -fvir-cxx=only */
static int destroyed;
struct D {
    int *where;
    ~D() { destroyed += *where; }
};
int values[3] = {1, 2, 4};
__attribute__((noinline)) void maybe(int i)
{
    if (i >= 0)
        throw i;
}
__attribute__((noinline)) void run(int *where, int k)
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
int main()
{
    for (int k = 0; k < 3; k++) {
        try {
            run(&values[k], k);
        } catch (int) {
        }
    }
    return destroyed != 7;
}
