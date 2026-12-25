/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.fct.def.default]/5: a comparison defaulted after its class is defined there, whether this unit uses it or
// not, and so are the specializations it calls (they were undefined symbols).
template <class T> struct Ref {
    T *p;
};
template <class T> bool operator==(const Ref<T> &a, const Ref<T> &b)
{
    return a.p == b.p;
}
template <class T> struct Inner {
    T value;
    template <class U> friend bool operator==(const Inner<U> &, const Inner<U> &);
};
template <class U> bool operator==(const Inner<U> &a, const Inner<U> &b)
{
    return a.value == b.value;
}
struct Held {
    Inner<long> inner;
    bool operator==(const Held &) const = default;
};
struct Unused {
    Ref<int> ref;
    Held held;
    bool operator==(const Unused &) const;
};
bool Unused::operator==(const Unused &) const = default;

struct Befriended {
    Ref<char> ref;
    friend bool operator==(const Befriended &, const Befriended &);
};
bool operator==(const Befriended &, const Befriended &) = default;

template <class T> struct Generic {
    Ref<T> ref;
    bool operator==(const Generic &) const;
};
template <class T> bool Generic<T>::operator==(const Generic &) const = default;

int main()
{
    short a, b;
    Generic<short> x{{&a}}, y{{&b}};
    return x == y || x != x;
}
