// [dcl.fct]/6: a member function declared through a typedef-name of a
// qualified function type has its cv-qualifier-seq; a member typedef keeps
// it in its type
struct S {
    typedef int F() const;
    typedef int G() &&;
    F get;
    G take;
    int v;
    constexpr (operator int)() const { return v + 1; }
};
int S::get() const { return v; }
int S::take() && { return v * 2; }

template <typename T> struct wrap { typedef T type; };
using qualified = wrap<int() const>::type;
int (S::*pm)() const = &S::get;
qualified S::*pq = &S::get;

int main()
{
    const S s{20};
    if (s.get() != 20 || S{4}.take() != 8 || int(s) != 21)
        return 1;
    if ((s.*pm)() != 20 || (s.*pq)() != 20)
        return 2;
    return 0;
}
