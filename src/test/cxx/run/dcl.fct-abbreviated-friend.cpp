/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.fct]/18, [temp.friend]/1: a friend declared with placeholder parameters is
// a function template, without a template-head or after its parameters
template <class T> concept Arithmetic = sizeof(T) > 1;
template <class T, class U> concept Same = __is_same(T, U);

template <int Unit> struct Literal {
    double value;
    friend constexpr Literal operator+(const Literal &l, const Literal &r)
    {
        return {l.value + r.value};
    }
    friend constexpr Literal operator+(const Literal &l,
                                       Arithmetic auto const &r)
    {
        return {l.value + r};
    }
    friend constexpr Literal operator+(Arithmetic auto const &l,
                                       const Literal &r)
    {
        return {l + r.value};
    }
};
static_assert((Literal<1>{1} + 2).value == 3 && (2 + Literal<2>{1}).value == 3);
static_assert((Literal<1>{1} + Literal<1>{4}).value == 5);

class Secret {
    int secret = 4;
    friend int peek(const Secret &s, auto k)
    {
        return s.secret + k;
    }
    friend int later(const Secret &s, Arithmetic auto k);
    template <class T> friend int both(const Secret &s, T t, auto k)
    {
        return s.secret + t * k;
    }
};
int later(const Secret &s, Arithmetic auto k)
{
    return s.secret - k;
}

// (/9: a constraint on the enclosing template's parameter)
template <class T> struct Holder {
    friend int size_of(Holder, Same<T> auto value)
    {
        return sizeof(value);
    }
};

int main()
{
    Secret s;
    if (peek(s, 2) != 6 || later(s, 1) != 3 || both(s, 2, 3) != 10)
        return 1;
    return size_of(Holder<char>(), 'c') + size_of(Holder<int>(), 1) - 5;
}
