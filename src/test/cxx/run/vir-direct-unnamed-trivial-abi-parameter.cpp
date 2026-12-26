/* cxx-run-requires: os!=windows */
/* (trivial_abi for Microsoft's ABI is refused) */
// an unnamed parameter of a trivial_abi class is destroyed by the callee: its
// destructor's definition is instantiated
//% flags -fvir-cxx=only
static int destroyed;
template <class T> struct __attribute__((trivial_abi)) Owner {
    T *p;
    explicit Owner(T *q) : p(q) {}
    Owner(Owner &&o) : p(o.p) { o.p = nullptr; }
    ~Owner() { destroyed += p != nullptr; }
};
struct Job {
};
struct Platform {
    virtual ~Platform() {}
    virtual void post(Owner<Job>) {}
};
int main()
{
    Job j;
    Platform p;
    p.post(Owner<Job>(&j));
    return destroyed != 1;
}
