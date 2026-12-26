// [dcl.link]/1, [impl.clang]: an operator function in an extern "C" block has
// C language linkage and is mangled all the same (<guiddef.h> read in one);
// /6: its declarations in several namespaces are one function's
#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

struct A {
    int a;
};
extern "C" {
inline bool operator==(const A &x, const A &y)
{
    static int calls;
    return ++calls && x.a == y.a;
}
bool operator!=(const A &x, const A &y);
bool operator!=(const A &x, const A &y)
{
    return !(x == y);
}
struct F {
    int f;
    friend bool operator<(F, F);
    friend bool operator>(F x, F y)
    {
        return y < x;
    }
};
bool operator<(F x, F y)
{
    return x.f < y.f;
}
namespace inner
{
struct S {
    int s;
};
S operator-(S x)
{
    return {-x.s};
}
} // namespace inner
}
namespace first
{
extern "C" A operator+(A, A);
}
namespace second
{
extern "C" A operator+(A x, A y)
{
    return {x.a + y.a};
}
} // namespace second

template <class T> bool same(T x, T y)
{
    return x == y;
}

int main()
{
    A a{1}, other{1};
    check(a == other && !(a != other) && same(a, other));
    F small{1}, large{2};
    check(small < large && large > small);
    check((-inner::S{3}).s == -3);
    using namespace first;
    using namespace second;
    check((a + other).a == 2);
    return 0;
}
