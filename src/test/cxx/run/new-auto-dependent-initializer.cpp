/* cxx-run-flags: -std=c++20 */
/* [dcl.type.auto.deduct]/2.2, [temp.dep.expr]/3: the placeholder of a new-expression is deduced
   where the template is instantiated when the initializer is type-dependent, and what is done with
   the pointer waits for it too (fuzztest's SmartPointerOfImpl) */
extern "C" int printf(const char *, ...);
inline void *operator new(decltype(sizeof 0), void *at) noexcept { return at; }

template <class T> struct Held {
    T *p;
    explicit Held(T *given) : p(given) {}
    ~Held() { delete p; }
};
const char *kind(int *) { return "int"; }
const char *kind(double *) { return "double"; }
const char *kind(const char **) { return "const char *"; }
const char *kind(int **) { return "int *"; }
template <class T> const char *kind(T *) { return "other"; }

struct Loud {
    int n;
    explicit Loud(int given) : n(given) {}
    Loud(Loud &&from) : n(from.n + 1) { from.n = 0; }
    ~Loud() { printf("~Loud %d\n", n); }
};
template <class T> struct Domain {
    T value;
    auto get(int by) const { return value + by; }
};

template <class T> int plain(T given)
{
    auto *p = new auto(given);
    Held held(new auto(given));
    printf("%s %d\n", kind(p), *p == given && *held.p == given);
    delete p;
    return sizeof(*p);
}
template <class T> auto braced(T given) { return new auto{given}; }
template <class T> auto to_const(T &given) { return new const auto(&given); }
template <class T> auto pointer(T *given) { return new auto *(given); }
template <class... T> auto from_pack(T... given) { return new auto(given...); }
template <class T> auto placed(void *at, T given) { return new (at) auto(given); }
template <class P> int *dependent_placement(P at) { return new (at) auto(7); }
template <class T> concept Small = sizeof(T) <= 4;
template <class T> auto constrained(T given) { return new Small auto(given); }
/* (substituted twice: into the member template, then for its call) */
template <class T> struct Outer {
    template <class U> static auto add(U u) { return new auto(T{} + u); }
};
template <class D> int through(const Domain<D> &d)
{
    Held<decltype(d.get(1))> held(new auto(d.get(1)));
    return static_cast<int>(*held.p);
}
/* [temp.deduct]/8: an expression that cannot be deduced removes the template */
template <class T> auto chosen(T given) -> decltype(new auto(given.missing), 1) { return 1; }
template <class T> int chosen(const T &) { return 2; }

int main()
{
    int n = 5;
    plain(3);
    plain(2.5);
    plain("text");
    plain(&n);
    int *b = braced(9);
    int *const *c = to_const(n);
    int **q = pointer(&n);
    int *one = from_pack(11);
    alignas(double) char room[sizeof(double)];
    double *at = placed(room, 1.5);
    printf("%d %d %d %d %g\n", *b, **c, **q, *one, *at);
    printf("%d\n", *dependent_placement(static_cast<void *>(room)));
    int *s = constrained(4);
    long *sum = Outer<long>::add(6);
    double *mixed = Outer<int>::add(0.25);
    printf("%d %ld %g %d %d\n", *s, *sum, *mixed, through(Domain<double>{2.5}), chosen(1));
    delete new auto(Loud(1));
    Loud *moved = [](auto &&from) { return new auto(static_cast<decltype(from)>(from)); }(Loud(3));
    delete moved;
    delete b; delete c; delete q; delete one; delete s; delete sum; delete mixed;
}
