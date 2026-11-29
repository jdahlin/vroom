// [expr.ass]/8: x = {v} of a class whose operator= functions beside the
// implicit ones (a converting one and a template) take no list assigns a
// temporary.  [over.match.best]/2.4: for an rvalue of the class the implicit
// C&& beats a forwarding reference's specialization.
extern "C" int printf(const char *, ...);
struct nil_t {
    explicit nil_t(int) {}
};
static int templated;
template <class T> struct opt {
    T v{};
    bool set = false;
    opt() = default;
    opt(const T &x) : v(x), set(true) {}
    opt &operator=(nil_t)
    {
        set = false;
        return *this;
    }
    template <class U> opt &operator=(U &&u)
    {
        templated++;
        set = true;
        return *this;
    }
};
struct holder {
    opt<const int *> p;
};
static int x = 5, y = 7;
int main()
{
    holder c;
    const int *q = &x;
    c.p = {q};
    printf("%d %d %d\n", c.p.set, *c.p.v, templated);
    c.p = opt<const int *>(&y);
    printf("%d %d %d\n", c.p.set, *c.p.v, templated);
    opt<const int *> t{q};
    c.p = static_cast<opt<const int *> &&>(t);
    printf("%d %d %d\n", c.p.set, *c.p.v, templated);
    c.p = t;
    printf("%d %d\n", c.p.set, templated);
    return 0;
}
