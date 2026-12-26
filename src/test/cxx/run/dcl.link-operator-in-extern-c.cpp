// [dcl.link]/1, [impl.clang]: an operator function in an extern "C" block is
// mangled and overloaded as one outside it (<guiddef.h> read in one)
#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

struct A {
    int a;
};
struct B {
    int b;
};
extern "C" {
inline bool operator==(const A &x, const A &y)
{
    return x.a == y.a;
}
inline bool operator==(const B &x, const B &y)
{
    return x.b != y.b;
}
bool operator!=(const A &x, const A &y)
{
    return !(x == y);
}
inline int plain(int x)
{
    return x;
}
}

int main()
{
    A a{1}, other{plain(1)};
    B b{1}, second{2};
    check(a == other && !(a != other) && b == second);
    return 0;
}
