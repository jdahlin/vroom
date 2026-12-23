/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.struct.bind]/4: a tuple-like structured binding of static storage
   duration, initialized once; [expr.type.conv]/2: void{}; [basic.link]: a
   function of a closure type */
using size_t = decltype(sizeof 0);
namespace std
{
template <class T> struct tuple_size;
template <size_t I, class T> struct tuple_element;
} // namespace std

static int made;
struct Pair {
    int a, b;
    Pair() : a(3), b(4)
    {
        made++;
    }
};
template <> struct std::tuple_size<Pair> {
    static constexpr int value = 2;
};
template <size_t I> struct std::tuple_element<I, Pair> {
    using type = int;
};
template <size_t I> int get(Pair p)
{
    if (I)
        return p.b;
    return p.a;
}

auto [x, y] = Pair();

static int &local()
{
    static auto [u, v] = Pair();
    return u;
}

auto closure = [](int i) { return i + 1; };
int use(decltype(closure) call)
{
    return call(4);
}

int main()
{
    void{};
    if (x != 3 || y != 4)
        return 1;
    local() = 9;
    if (local() != 9 || made != 2)
        return 2;
    if (use(closure) != 5)
        return 3;
    return 0;
}

/* [abi:mangle.name]: the second declaration of one name in a function */
int again()
{
    static auto [u, v] = Pair();
    {
        static auto [u, v] = Pair();
        return u + v;
    }
}
