// a returned local whose scope also holds a destructor that throws: the
// exception still destroys the returned object ([except.ctor]/2)
/* cxx-run-flags: -fexceptions */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: the direct builder names its LSDA and personality reference differently */
static int result_destroyed;
struct R {
    int n = 0;
    R() {}
    R(const R &) { n = 99; }
    ~R() { result_destroyed++; }
};
struct D {
    ~D() noexcept(false) { throw 1; }
};
__attribute__((noinline)) R make()
{
    {
        R r;
        D d;
        return r;
    }
}
int main()
{
    try {
        R x = make();
    } catch (int) {
    }
    return result_destroyed != 1;
}
