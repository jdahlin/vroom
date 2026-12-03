// [temp.expl.spec]/2, [namespace.memdef]/2: an explicit specialization of a
// function template declared in an enclosing namespace of the template
// with a qualified declarator-id (LLVM's
// template <> void llvm::invalidateParentIListOrdering(BasicBlock *BB)):
// the names after the declarator-id are looked up in the namespace
namespace llvm {
struct B {
    int v;
    void touch() { v += 10; }
};
static int bias()
{
    return 100;
}
template <class T> void invalidate(T *);
template <class T> int count(T *, int);
namespace inner {
template <class T> int twice(T);
} // namespace inner
} // namespace llvm

template <> void llvm::invalidate(B *b)
{
    b->touch();
    b->v += bias();
}

template <> int llvm::count<llvm::B>(B *b, int n)
{
    return b->v + n;
}

template <> int llvm::inner::twice(int x)
{
    return 2 * x;
}

int main()
{
    llvm::B b = {0};
    llvm::invalidate(&b);
    if (b.v != 110)
        return 1;
    if (llvm::count(&b, 1) != 111)
        return 2;
    if (llvm::inner::twice(21) != 42)
        return 3;
    return 0;
}
