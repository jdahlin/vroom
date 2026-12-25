/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.over.link]: redeclarations whose requires-clauses and signatures
   have dependent expressions are the same template; ones that differ
   overload */
template <class T, class U>
concept same = __is_same(T, U);

struct Probe {
    static constexpr int size = 4;
    int get() const { return size; }
};

namespace std {
class type_info
{
    int unused;
};
}

/* requires-expressions, their parameters named apart */
template <class T>
    requires requires(T a) {
        a.get();
        typename T::missing;
    }
int f(T);
template <class T>
    requires requires(T b) {
        b.get();
        typename T::missing;
    }
int f(T)
{
    return 1;
}
template <class T>
    requires requires(T c) {
        { c.get() } noexcept -> same<int>;
    }
int f(T);
template <class T>
    requires requires(T d) {
        c_style(d);
    }
int f(T);
template <class T>
    requires requires(T e) {
        e.get();
        requires sizeof(T) > 0;
    }
int f(T);
template <class T>
    requires requires(T x) {
        x.get();
        requires sizeof(T) > 0;
    }
int f(T value)
{
    return value.get() + 1;
}

/* dependent signatures */
template <class T> auto g(T t) -> decltype(new T(t), int());
template <class T> auto g(T u) -> decltype(new T(u), int()) { return 2; }
template <class T> auto h(T t) -> decltype(delete new T(t), int());
template <class T> auto h(T u) -> decltype(delete new T(u), int()) { return 3; }
template <class T> auto i(T t) -> decltype(t = T{t}, int());
template <class T> auto i(T u) -> decltype(u = T{u}, int()) { return 4; }
template <class T> auto j(T t) -> decltype(throw t, sizeof("ab"), int());
template <class T> auto j(T u) -> decltype(throw u, sizeof("ab"), int())
{
    return 5;
}
template <class T> int k(char (*)[sizeof(typeid(T))] = nullptr);
template <class T> int k(char (*)[sizeof(typeid(T))]) { return 6; }

int main()
{
    Probe p;
    if (f(p) != 5)
        return 1;
    if (g(1) != 2)
        return 2;
    if (h(1) != 3)
        return 3;
    if (i(1) != 4)
        return 4;
    if (k<int>(nullptr) != 6)
        return 6;
    return 0;
}
