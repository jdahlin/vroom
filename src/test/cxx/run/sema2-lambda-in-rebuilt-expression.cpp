/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.alias]/2, [expr.prim.req]: a generic lambda in an alias template's or
   a default argument's expression that another template names with its own
   parameters: the body is instantiated twice, with the arguments of each */
extern "C" int printf(const char *, ...);

template <bool B, class T, class F> struct Choose {
    using type = T;
};
template <class T, class F> struct Choose<false, T, F> {
    using type = F;
};
template <class U, class A = int> struct Vec {
    U u;
};
template <class U> struct Set {
    U u;
};

/* "is a specialization of", by an alias and by a default argument */
template <class T>
using Size = typename Choose<requires(T t) {
    []<class U, class A>(const Vec<U, A> &) {}(t);
}, long long, char>::type;
template <class T> struct Holder {
    Size<T> n;
    char c;
};
template <class T, bool B = requires(T t) {
              []<class U, class A>(const Vec<U, A> &) {}(t);
          }>
struct IsVec {
    static constexpr bool value = B;
};
template <class Pad, class T> struct Asks {
    static constexpr bool value = IsVec<T>::value;
};

/* the parameters of the two templates are in another order, and each is
   named in the body */
template <class A, class B>
constexpr int sizes = [](auto x) { return int(sizeof(A) * 100 + sizeof(B) * 10 + sizeof(x)); }(char());
template <class A, class B>
using Array = int (*)[1 * [](auto x) { return sizeof(A) * 16 + sizeof(B) * 4 + sizeof(x); }(B())];
template <class X, class Y> struct Swapped {
    Array<Y, X> a;
    static constexpr int s = sizes<Y, X>;
};

/* a generic lambda in a generic lambda, and in one that is not */
template <class T>
using Nested = int (*)[1 * [](auto x) {
    return [](auto y) { return sizeof(T) + sizeof(y) * 2; }(short()) + sizeof(x) * 16;
}(T())];
template <class T>
using Within = int (*)[1 * [](T x) {
    return [x](auto y) { return x + sizeof(T) + y; }(2);
}(3)];
template <class P, class T> struct Two {
    Nested<T> n;
    Within<T> w;
};

/* captures, one of them of a pack, and a pack in the body */
template <int N, class... T>
using Packed = int (*)[1 * [](T... t) {
    return [t..., n = N](auto... u) { return (0 + ... + t) + n + sizeof...(u) + (0 + ... + sizeof(T)); }(t..., 1);
}(T(2)...)];
template <class A, class... T> struct Packs {
    Packed<5, T...> p;
};

/* through three templates */
template <class T> using Again = Nested<T *>;
template <class T> struct Third {
    Again<T> a;
};

int main()
{
    printf("%d %d %d\n", (int)sizeof(Holder<Vec<int>>), (int)sizeof(Holder<Set<int>>), (int)sizeof(Holder<int>));
    printf("%d %d\n", Asks<int, Vec<char>>::value, Asks<int, Set<char>>::value);
    printf("%d %d\n", (int)sizeof(*Swapped<char, long long>().a), Swapped<char, long long>::s);
    printf("%d %d\n", (int)sizeof(*Two<char, long long>().n), (int)sizeof(*Two<char, short>().w));
    printf("%d\n", (int)sizeof(*Packs<char, short, long long>().p));
    printf("%d\n", (int)sizeof(*Third<char>().a));
}
