/* cxx-run-flags: -std=c++20 -fsema2 */
/* [conv.mem]/2, [conv.ptr]/3: constant pointers to a member of a class that is
   a base class more than once, and to a virtual base class */
extern "C" int printf(const char *, ...);
struct Base { int n; int get() const { return n; } };
template <int N> struct Mid : Base { int own = N; };
struct Derived : Mid<0>, Mid<1> {};
struct More { long pad; };
struct Last : More, Derived {};
constexpr int Derived::*first = (int Mid<0>::*)&Mid<0>::n;
constexpr int Derived::*second = (int Mid<1>::*)&Mid<1>::n;
static_assert(first != second);
constexpr int Last::*third = second;
constexpr int (Derived::*call)() const = (int (Mid<1>::*)() const)&Base::get;
constexpr int Mid<1>::*back = (int Mid<1>::*)second;
static_assert(back == (int Mid<1>::*)&Base::n);
constexpr Last make() { Last l{}; l.Mid<0>::n = 10; l.Mid<1>::n = 20; return l; }
constexpr Last last = make();
constexpr const Derived &part = last;
static_assert(part.*first == 10 && part.*second == 20 && last.*third == 20);
template <int Derived::*P> int read(const Derived &d) { return d.*P; }
int Derived::*stored = second;
int (Derived::*stored_call)() const = call;
struct V { int v; };
struct L : virtual V { int l; };
struct R : virtual V { int r; };
struct D : L, R { int d; };
struct E : D { int e; };
D d;
E e;
constexpr L *left = &e;
constexpr V *shared = left;
constexpr R *right = &d;
constexpr V *other = right;
static_assert(shared == (V *)(R *)&e);
int main()
{
    Last l = last;
    printf("%d %d %d\n", l.*first, l.*second, l.*third);
    printf("%d %d\n", (l.*call)(), (l.*stored_call)());
    printf("%d %d %d\n", read<first>(l), read<second>(l), l.*stored);
    printf("%d %d\n", static_cast<V *>(left) == shared,
           static_cast<V *>(right) == other);
}
