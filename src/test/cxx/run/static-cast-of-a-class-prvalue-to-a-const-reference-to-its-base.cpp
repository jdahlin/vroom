/* [expr.static.cast]/4, [dcl.init.ref]/5.4.1: static_cast<const B &>(prvalue
   of D) binds the base subobject of the temporary (Boost.Test's
   static_cast<const lazy_ostream &>(lazy_ostream::instance() << x)) */
struct Base {
    int v;
    int get() const
    {
        return v;
    }
};

struct Derived : Base {
    explicit Derived(int x)
    {
        v = x;
    }
};

static Derived make(int x)
{
    return Derived(x);
}

static int through(const Base *p)
{
    return p->get();
}

int main()
{
    int a = through(&static_cast<const Base &>(make(7)));
    const Base &r = static_cast<const Base &>(make(35));
    return a + r.get() == 42 ? 0 : 1;
}
