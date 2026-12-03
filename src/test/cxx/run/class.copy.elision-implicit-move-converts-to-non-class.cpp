// [class.copy.elision]/3: returning a local object of a class with an
// implicit move constructor by a conversion function to a non-class type;
// the conversion function does not care about the object's value category.
static int live;
struct Handle {
    int *p = nullptr;
    Handle() = default;
    Handle(int *q) : p(q) { live++; }
    Handle(const Handle &o) : p(o.p) { live++; }
    ~Handle() { live--; }
};
template <class X> struct Tracking {
    Handle h;
    Tracking(X *q) : h(q) {}
    operator X *() const { return h.p; }
};
static int *f(int *q)
{
    Tracking<int> t(q);
    return t;
}
int main()
{
    int v = 1;
    if (f(&v) != &v)
        return 1;
    if (live != 0)
        return 2;
    return 0;
}
