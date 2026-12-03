// [class.copy.ctor]/10.1: a union's defaulted copy constructor is deleted
// when a variant member has a non-trivial copy constructor, even one that
// is usable.  The classes around such a union then have deleted defaulted
// copies too, and completing an instantiation of them must not define those
// (libc++'s std::variant<std::string, int>: its __union of an
// __alt<std::string> declares __union(const __union&) = default).
#include <stdio.h>

struct Text {
    int n;
    Text(int v) : n(v) {}
    Text(const Text &o) : n(o.n + 1) {}
    ~Text() {}
};
struct Tag {};

template <unsigned I, class T> struct Alt {
    T value;
    explicit Alt(const T &v) : value(v) {}
};

template <unsigned I, class... Ts> union Storage;
template <unsigned I> union Storage<I> {};
template <unsigned I, class T, class... Ts> union Storage<I, T, Ts...> {
    char dummy;
    Alt<I, T> head;
    Storage<I + 1, Ts...> tail;
    constexpr Storage(Tag) : dummy(0) {}
    Storage(const T &v) : head(v) {}
    Storage(const Storage &) = default;
    Storage(Storage &&) = default;
    ~Storage() {}
};

template <class... Ts> class Base {
public:
    explicit constexpr Base(Tag t) : data(t), index(-1) {}
    template <class T> explicit Base(const T &v) : data(v), index(0) {}
    Storage<0, Ts...> data;
    int index;
};

template <class... Ts> class Mid : public Base<Ts...> {
public:
    using Base<Ts...>::Base;
    Mid(const Mid &) = default;
    Mid(Mid &&) = default;
    ~Mid()
    {
        if (this->index == 0)
            this->data.head.~Alt<0, Text>();
    }
};

template <class... Ts> class Top : public Mid<Ts...> {
public:
    using Mid<Ts...>::Mid;
    Top(const Top &o) : Mid<Ts...>(o.data.head.value) {}
    Top(Top &&) = default;
};

static Top<Text, int> copy(const Top<Text, int> &v)
{
    return v;
}

int main()
{
    Top<Text, int> a(Text(40));
    Top<Text, int> b = copy(a);
    printf("%d %d\n", a.data.head.value.n, b.data.head.value.n);
    return b.data.head.value.n == 42 ? 0 : 1;
}
