/* [temp.arg]/2: decltype(e)::x() is a call, a non-type argument, where x is a
   function, and the type-id of a function type where x is a type */
struct S {
    static constexpr int size() { return 3; }
    template <int I> static constexpr int at() { return I; }
    using T = int;
};
template <int N> struct Value {
    static constexpr int value = N;
};
template <class> struct Named {
    static constexpr int value = 0;
};
template <> struct Named<int()> {
    static constexpr int value = 1;
};
template <int I> constexpr int chosen() { return 10 + I; }
template <class T> constexpr int chosen() { return 20 + Named<T>::value; }

S s;
static_assert(Value<decltype(s)::size()>::value == 3);
static_assert(Value<decltype(s)::size() + 1>::value == 4);
static_assert(Value<decltype(s)::at<4>()>::value == 4);
static_assert(Named<decltype(s)::T()>::value == 1);
static_assert(chosen<decltype(s)::size()>() == 13);
static_assert(chosen<decltype(s)::T()>() == 21);

/* what follows the () makes it a type-id only */
template <class T, class U> struct Same {
    static constexpr bool value = false;
};
template <class T> struct Same<T, T> {
    static constexpr bool value = true;
};
static_assert(Same<decltype(s)::T() const, int() const>::value);
static_assert(Same<decltype(s)::T() volatile, int() volatile>::value);
static_assert(Same<decltype(s)::T() const &, int() const &>::value);
static_assert(Same<decltype(s)::T() &&, int() &&>::value);
static_assert(Same<decltype(s)::T() noexcept, int() noexcept>::value);
/* ... and an operator an expression only */
static_assert(Value<decltype(s)::size() == 3>::value == 1);
/* the argument's end may be the >> or the ellipsis */
static_assert(Named<Value<decltype(s)::size()>>::value == 0);
template <int... N> struct Values {
    static constexpr int count = sizeof...(N);
};
template <class... U> struct Expanded {
    using type = Values<decltype(U())::size()...>;
};
static_assert(Expanded<S, S>::type::count == 2);

/* (a dependent one) */
template <class U> int in_template(U u)
{
    return Value<decltype(u)::size()>::value + chosen<decltype(u)::size()>();
}

int main() { return in_template(s) == 16 ? 0 : 1; }
