// an argument the callee destroys, then a later argument that throws: the
// caller destroys the first one
/* cxx-run-flags: -fexceptions */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: the direct builder names its LSDA and personality reference differently */
static int destroyed;
struct __attribute__((trivial_abi)) Owner {
    int *p;
    explicit Owner(int *q) : p(q) {}
    Owner(Owner &&o) : p(o.p) { o.p = nullptr; }
    ~Owner() { destroyed += p != nullptr; }
};
int slot;
__attribute__((always_inline)) inline int take(Owner, int v) { return v; }
__attribute__((noinline)) int second() { throw 1; }
int main()
{
    try {
        take(Owner(&slot), second());
    } catch (int) {
    }
    return destroyed != 1;
}
