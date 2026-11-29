// A virtual base and a member declaring both copy and move constructors: the
// implicit copy assignment operator is not deleted ([class.copy.assign]/2
// speaks of a move constructor the class definition declares, not of the
// implicitly declared one).
extern "C" int printf(const char *, ...);

struct T {
    T() = default;
    T(T &&) {}
    T(const T &) {}
    T &operator=(const T &) { return *this; }
};
struct V {
    int v;
};
struct C : virtual V {
    T t;
};

template <class X> X &lvalue();

int main()
{
    int a = sizeof(lvalue<C>() = lvalue<const C>());
    int b = __is_assignable(C &, const C &);
    printf("%d %d %d\n", a == sizeof(C), b, (int)__is_assignable(C &, C &&));
}
