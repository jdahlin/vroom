/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.arg.explicit], [temp.over.link]: the explicit arguments of a
   dependent call wait for each candidate, which converts them to its own
   parameters' types, whatever the order of the declarations; those of a
   known template named among them are converted to its parameters' at once.
   [temp.arg]/1: an argument may name a variable template's specialization, a
   concept's or a class template, whatever the parameter */
enum E { e0, e1, e2 };
template <int N> constexpr int v = N;
template <> constexpr int v<3> = 100;
template <char C> constexpr int c = C;
template <int N> struct B { static constexpr int value = N; int m[N + 1]; };
template <> struct B<3> { static constexpr int value = 50; char m; };
template <int... N> constexpr int sum = (0 + ... + N);
template <class T, int N = 7> constexpr int d = N + sizeof(T);

struct Early {
    template <int N> int f(int) { return N; }
    template <char N> int f(char) { return N + 1000; }
    template <class T> int f(int) { return 2000 + sizeof(T); }
    template <template <int> class X, int N> int t() { return X<N>::value; }
};
struct Late {
    template <class T> int f(int) { return 2000 + sizeof(T); }
    template <char N> int f(char) { return N + 1000; }
    template <int N> int f(int) { return N; }
};
template <int N> int free_(int) { return N; }
template <class T> int free_(int) { return 3000 + sizeof(T); }
template <int N> int free_(int *) { return N + 5; }

template <class T, int N, int... P> struct Use {
    static int a(T t) { return t.template f<v<N + 1>>(0); }
    static int b(T t) { return t.template f<B<N + 1>::value>(0); }
    static int c(T t) { return t.template f<sizeof(B<N + 1>)>(0); }
    static int d(T t) { return t.template f<::c<N + 256 - 256>>(0); }
    static int e(T t) { return t.template f<sum<P..., N>>(0); }
    static int f(T t) { return t.template f<B<N + 1>>(0); }
    static int g(T t) { return t.template f<::d<T>>(0); }
    static int h(T t) { return t.template f<N>('a'); }
    static int i(int t) { return free_<v<N + 1>>(t); }
    static int j(int t) { return free_<sizeof(B<N + 1>)>(&t); }
    static int k(int t) { return free_<B<N + 1>>(t); }
    static int l(T t) { return t.template f<N + 1 == 3 ? v<N + 1> : 0>(0); }
    static int m(T t) { return t.template f<E(N)>(0); }
};
template <class T> int all()
{
    using U = Use<T, 2, 10, 20>;
    T t;
    int got[] = {U::a(t), U::b(t), U::c(t), U::d(t), U::e(t), U::f(t), U::g(t), U::h(t), U::i(0), U::j(0), U::k(0), U::l(t), U::m(t)};
    int want[] = {100, 50, 1, 2, 32, 2001, 8, 1002, 100, 6, 3001, 100, 2};
    for (int i = 0; i < 13; i++)
        if (got[i] != want[i])
            return i + 1;
    return 0;
}
template <class T, int N> int templates(T t) { return t.template t<B, N + 1>(); }

namespace n {
template <int N> struct Q { static constexpr int value = N + 70; };
template <class T> concept Small = sizeof(T) == 1;
template <class T> constexpr int fn() { return 9; }
}
using namespace n;
template <class T> int which(int) { return 1; }
template <auto N> int which(int) { return 2; }
struct Holder {
    template <int N> struct M { static constexpr int value = N + 90; };
};
/* a class template's name, alone or qualified, for a dependent call */
template <class T, class H> int qualified(T t)
{
    if (t.template t<n::Q, 1>() != 71)
        return 1;
    if (t.template t<::B, 1>() != 1)
        return 2;
    if (t.template t<H::template M, 1>() != 91)
        return 3;
    return 0;
}
/* the class template a parameter is */
template <class T, template <int> class X> int passed(T t)
{
    return t.template t<X, 4>();
}

int main()
{
    if (which<v<3>>(0) != 2 || which<Small<int>>(0) != 2 || which<fn<int>>(0) != 2 || which<B<3>>(0) != 1)
        return 60;
    if (int bad = qualified<Early, Holder>(Early()))
        return 60 + bad;
    if (passed<Early, Q>(Early()) != 74)
        return 70;
    if (int bad = all<Early>())
        return bad;
    if (int bad = all<Late>())
        return 20 + bad;
    return templates<Early, 2>(Early()) - 50;
}
