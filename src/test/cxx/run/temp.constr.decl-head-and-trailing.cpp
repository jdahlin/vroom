/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.constr.decl]/3: a template's associated constraints are its
// template-head's requires-clause and its trailing one, both
template <class T> concept Word = sizeof(T) == 4;
template <class T> concept Integral = __is_integral(T);

template <class T> requires Word<T> int kind(T) requires Integral<T>;
template <class T> requires Word<T> int kind(T)
{
    return 2;
}
template <class T> int kind(T)
{
    return 3;
}
template <class T> requires Word<T> int kind(T) requires Integral<T>
{
    return 1;
}

template <class R> struct Primitive {
    R raw;
    template <class T>
        requires Word<T>
    Primitive(T value) requires(requires { { R(value) }; }) : raw(value)
    {
    }
    template <class T>
        requires Word<T>
    Primitive(Integral auto unit, T value)
        requires(requires { { R(unit + value) }; })
        : raw(unit + value)
    {
    }
    template <class T>
        requires Word<T>
    int own(T) requires(sizeof(*this) == sizeof(T))
    {
        return 1;
    }
    template <class T> int own(T)
    {
        return 2;
    }
};
struct None {
};
static_assert(!__is_constructible(Primitive<int>, char) &&
              !__is_constructible(Primitive<None>, int) &&
              __is_constructible(Primitive<int>, float));

int main()
{
    if (kind(1) != 1 || kind(1.0f) != 2 || kind(1.0) != 3 || kind('c') != 3)
        return 1;
    Primitive<int> p(2);
    Primitive<long long> q(1, 2);
    return p.raw + q.raw + p.own(1) + q.own(1) - 8;
}
