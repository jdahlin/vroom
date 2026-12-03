// [over.ics.list], [over.best.ics], [temp.inst]/4, [basic.def.odr]/4: forming
// the conversion sequence of a braced argument to a candidate's class
// parameter odr-uses no constructor: the copying constructor of Pair that the
// not chosen overload would call (ill-formed for a move-only value) is not
// instantiated.  insert({lvalue, prvalue}) chooses the non-template
// overload taking std::pair&&, as clang does.
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> struct remove_reference<T &&> { using type = T; };
template <class T> typename remove_reference<T>::type &&move(T &&t)
{
    return static_cast<typename remove_reference<T>::type &&>(t);
}
template <class A, class B> struct pair {
    A first;
    B second;
    template <class U1, class U2>
    pair(U1 &&a, U2 &&b) : first(static_cast<U1 &&>(a)), second(static_cast<U2 &&>(b)) {}
};
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class A, class B> struct is_same { static constexpr bool value = false; };
template <class A> struct is_same<A, A> { static constexpr bool value = true; };
template <class A, class B> constexpr bool is_same_v = is_same<A, B>::value;
}

// a move-only value
struct Owner {
    int *p;
    Owner(int *q) : p(q) {}
    Owner(Owner &&o) : p(o.p) { o.p = nullptr; }
    Owner(const Owner &) = delete;
};

template <class K, class V> struct Pair {
    K first;
    V second;
    Pair(const K &k, const V &v) : first(k), second(v) {}
    Pair(K &&k, V &&v) : first(std::move(k)), second(std::move(v)) {}
};

template <class K, class V, class B = Pair<K, V>> struct Map {
    int insert(const std::pair<K, V> &) { return 1; }
    int insert(std::pair<K, V> &&) { return 2; }
    template <class X = B,
              class = std::enable_if_t<!std::is_same_v<X, std::pair<K, V>>>>
    int insert(const X &) { return 3; }
    template <class X = B,
              class = std::enable_if_t<!std::is_same_v<X, std::pair<K, V>>>>
    int insert(X &&) { return 4; }
};

// a chosen constructor is still instantiated and run
struct Holder {
    int v;
    Holder(const int &a, const int &b) : v(a + b) {}
};
static int take(const Holder &h) { return h.v; }

struct T {
    long t;
};

int main()
{
    Map<long, Owner> m;
    T b{1};
    if (m.insert({b.t, Owner(nullptr)}) != 2)
        return 1;
    int x = 3, y = 4;
    if (take({x, y}) != 7)
        return 2;
    return 0;
}
