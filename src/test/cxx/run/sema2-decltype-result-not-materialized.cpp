/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.type.decltype], [class.temporary]: a call that is a decltype's
   operand, parenthesized or the right of a comma, materializes no
   temporary: its class may be incomplete or have a deleted destructor */
struct Z;
Z incomplete();
Z (*through)();
using A = decltype(through());
using B = decltype((0, incomplete()));
struct X {
    ~X() = delete;
};
X made();
X (*pointer)();
struct Y {
    X member();
    X operator+(int);
    X operator()();
};
Y y;
using C = decltype(made());
using D = decltype((pointer()));
using E = decltype(y.member());
using F = decltype(y + 1);
using G = decltype(y());
template <class T> using Called = decltype(static_cast<T *>(nullptr)->member());
Called<Y> *h;
template <class T> void instantiated(T t)
{
    using U = decltype(t());
    U *u = nullptr;
    (void)u;
}
auto trailing() -> decltype(made()) *;
template <class T>
concept Calls = requires(T t) { t(); };
static_assert(!Calls<X (*)()>);
struct Kept {
    int left;
    Kept() : left(0)
    {
    }
    ~Kept()
    {
        left++;
    }
};
int destroyed;
struct Counted {
    ~Counted()
    {
        destroyed++;
    }
    operator int() const
    {
        return 3;
    }
};
struct Holder {
    int n = (Counted());
    Counted whole = (Counted());
};

int main()
{
    instantiated(pointer);
    int n = 0;
    {
        Holder holder;
        n += holder.n != 3 || destroyed != 1;
    }
    n += destroyed != 2;
    return n;
}
