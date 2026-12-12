// cxx-run-flags: -std=c++11
// [over.match.ctor], [over.best.ics]/4: copy-initialization of a class
// from an xvalue of the class considers user-defined conversions for the
// constructors' parameters: auto_ptr's auto_ptr_ref idiom, Ptr(PtrRef)
// by Ptr::operator PtrRef(), where Ptr(Ptr &) cannot take the rvalue;
// [class.copy.elision]/3: return p; takes p as that rvalue first.
struct Ptr;
struct PtrRef {
    Ptr *from;
};
struct Ptr {
    int *p;
    explicit Ptr(int *q) : p(q) {}
    Ptr(Ptr &o) : p(o.p) { o.p = 0; }
    Ptr(PtrRef r) : p(r.from->p) { r.from->p = 0; }
    operator PtrRef()
    {
        PtrRef r;
        r.from = this;
        return r;
    }
};

static int value = 42;

Ptr make()
{
    Ptr p(&value);
    return p;
}

int main()
{
    Ptr a = make();
    if (a.p != &value)
        return 1;
    Ptr b(a);
    if (a.p || b.p != &value)
        return 2;
    Ptr c = static_cast<Ptr &&>(b);
    if (b.p || c.p != &value)
        return 3;
    return 0;
}
