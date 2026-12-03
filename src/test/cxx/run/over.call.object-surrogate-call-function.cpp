// [over.call.object]/2-3: an object of class type with no operator() but a
// non-explicit conversion function to a pointer to function is called through
// a surrogate call function (LLVM's cl::opt<FunctionPassCtor> ISHeuristic).
struct S {
    int x;
};
typedef S *(*FP)(int *, int);
struct Base {
    FP v;
    operator FP() const { return v; }
};
struct Opt : Base {
    Opt &operator=(FP f)
    {
        v = f;
        return *this;
    }
};
S s;
S *mk(int *p, int n)
{
    s.x = *p + n;
    return &s;
}
Opt o;
S *call(int *p)
{
    return o(p, 1);
}
int main()
{
    o = &mk;
    int i = 41;
    S *r = call(&i);
    if (r != &s)
        return 1;
    if (s.x != 42)
        return 2;
    return 0;
}
