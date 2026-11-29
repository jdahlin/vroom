/* [namespace.udecl]/14: a pack of using-declarators bringing each base's
   member function template operator() beside the class's own: all are
   candidates (libc++'s variant converting constructor's overload set) */
extern "C" int printf(const char *, ...);

template <class T, int I> struct Overload {
    template <class U> int operator()(T, U &&) const { return I; }
};

template <class... Bases> struct All : Bases... {
    int operator()() const { return 100; }
    using Bases::operator()...;
};

struct A {
    int s;
};
struct B {
    long s;
};
struct C {
    char s;
};

int main()
{
    All<Overload<A, 1>, Overload<B, 2>, Overload<C, 3>> all;
    printf("%d %d %d %d\n", all(), all(A{0}, 0), all(B{0}, 0), all(C{0}, 0));
    return 0;
}
