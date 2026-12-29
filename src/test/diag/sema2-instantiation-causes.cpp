//% flags -std=c++20
/* a static_assert that fails ends its class's instantiation; an invalid type's
   error says why */
template <class T> constexpr bool is_int = false;
template <class T> struct Asserts {
    static_assert(is_int<T>, "no int");
    using type = typename T::type;
    int value;
    typename T::other other;
};
Asserts<char> asserts;
struct Derived : Asserts<long> {
    void f() override;
};
template <class T> struct Named {
    using type = typename T::type;
};
struct Empty {};
Named<int> of_int;
Named<Empty> of_class;
template <class T> constexpr bool of_type = is_int<typename T::type>;
template <class T> bool g() { return of_type<T>; }
bool in_function = g<int>();
