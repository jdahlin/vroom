/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.def.odr], [abi:closure-types]: the closure types of an inline
   function, in the order clang numbers them: one in the default argument of a
   lambda-expression's parameter, or in its init-capture, before that lambda's;
   and a default argument's in a friend a class template defines */
extern "C" int printf(const char *, ...);
inline int parameter()
{
    auto l = [](int x = [](int y) { static int n; return ++n + y; }(1)) {
        static int o = 100;
        return x + ++o;
    };
    return l();
}
inline int capture()
{
    auto l = [c = [](int y) { static int n; return ++n + y; }(1)](int x) {
        static int o = 200;
        return x + ++o + c;
    };
    return l(1);
}
template <class T> int instantiated()
{
    auto l = [c = [](int y) { static int n; return ++n + y; }(1)](
                 int x, int z = [](int y) { static int m; return ++m + y; }(5)) {
        static int o = 300;
        return x + ++o + c + z;
    };
    return l(1);
}
template <class T> struct Befriends {
    friend int plain(Befriends, int a = [](auto x) { return x; }(1),
                     int b = [](T x) { return x; }(2))
    {
        return a + b + [](auto x) { return x + 100; }(1);
    }
    template <class U>
    friend int generic(Befriends, U, int a = [](auto x) { return x; }(3))
    {
        return a + [](auto x) { return x + 200; }(1);
    }
};
int main()
{
    for (int i = 0; i < 2; i++)
        printf("%d %d %d\n", parameter(), capture(), instantiated<int>());
    printf("%d %d\n", plain(Befriends<int>()), generic(Befriends<int>(), 1));
}
