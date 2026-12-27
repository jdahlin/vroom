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

/* (a dependent one) */
template <class U> int in_template(U u)
{
    return Value<decltype(u)::size()>::value + chosen<decltype(u)::size()>();
}

int main() { return in_template(s) == 16 ? 0 : 1; }
