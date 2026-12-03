// [dcl.init.aggr]/16, [over.ics.list]: a braced list of clauses does not convert
// to an aggregate with no elements (a class with only an empty base): the
// constructor taking it is no candidate beside the initializer_list one
// (llvm::StringSet<>({...}) and explicit StringSet(MallocAllocator))
namespace std {
template <class T> struct initializer_list {
    const T *b;
    unsigned long n;
    initializer_list(const T *p, unsigned long s) : b(p), n(s) {}
    initializer_list() : b(0), n(0) {}
    const T *begin() const { return b; }
    unsigned long size() const { return n; }
};
} // namespace std
struct Str {
    const char *p;
    Str(const char *s) : p(s) {}
};
template <class D> struct AB { void d() {} };
struct Alloc : AB<Alloc> {
    void *allocate(int) { return 0; }
};
template <class A> struct Base {
    A a;
    int count;
    Base() : count(0) {}
    explicit Base(A x) : a(x), count(-1) {}
};
template <class A = Alloc> struct Set : Base<A> {
    using AllocatorTy = A;
    Set() = default;
    Set(std::initializer_list<Str> l) { this->count = (int)l.size(); }
    explicit Set(AllocatorTy a) : Base<A>(a) {}
};
static Set<> &get()
{
    static Set<> o({"a", "b", "c"});
    return o;
}
int main()
{
    if (get().count != 3)
        return 1;
    return 0;
}
