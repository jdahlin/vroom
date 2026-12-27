// cxx-run-flags: -std=c++23
// [temp.mem]/1, [temp.over.link]/6: the head of a member template defined
// outside its class names another class template with the class's parameters
// for arguments: that is no current instantiation, and the heads are the
// same (mdds's multi_type_matrix)
extern "C" int printf(const char *, ...);

template <class T, class List> struct listed {
    static constexpr bool value = false;
};
template <class... Ts> struct types;
template <class T, class... Ts> struct listed<T, types<T, Ts...>> {
    static constexpr bool value = true;
};
template <class T, class U, class... Ts> struct listed<T, types<U, Ts...>> {
    static constexpr bool value = listed<T, types<Ts...>>::value;
};
template <class T, class List> concept in = listed<T, List>::value;
template <class Traits> struct list_of {
    using type = typename Traits::list;
};

template <class Traits> struct Matrix {
    using position = int;
    template <in<typename list_of<Traits>::type> T> int set(position, const T &);
    template <class T, typename list_of<Traits>::type * = nullptr>
    int get(position);
    template <class T> struct Inner {
        template <in<typename list_of<Traits>::type> U> int deep(U);
    };
    template <class U, typename Matrix<Traits>::position = 3> int current(U);
};
template <class Traits>
template <in<typename list_of<Traits>::type> T>
int Matrix<Traits>::set(position p, const T &)
{
    return p + static_cast<int>(sizeof(T));
}
template <class Traits>
template <class T, typename list_of<Traits>::type *>
int Matrix<Traits>::get(position p)
{
    return p;
}
template <class Traits>
template <class T>
template <in<typename list_of<Traits>::type> U>
int Matrix<Traits>::Inner<T>::deep(U)
{
    return static_cast<int>(sizeof(T) * 10 + sizeof(U));
}
template <class Traits>
template <class U, typename Matrix<Traits>::position N>
int Matrix<Traits>::current(U)
{
    return N;
}

struct Traits {
    using list = types<char, short, long>;
};

int main()
{
    Matrix<Traits> m;
    Matrix<Traits>::Inner<short> inner;
    printf("%d %d %d %d\n", m.set(100, short{}), m.get<int>(7),
           inner.deep(char{}), m.current(1));
}
