// [abi:expressions]: a member's requires-clause calling a member function
// template of its class, its template-arguments enumerators or literals
enum Status { a, b, c };

template <Status... states> struct InState {
    template <Status... allowed> static consteval bool any()
    {
        return ((allowed == a) || ...) && sizeof...(states) > 0;
    }
    int set(int v)
        requires(any<a, b>())
    {
        return v;
    }
    int get() const
        requires(any<a, c>());
};

template <Status... states>
int InState<states...>::get() const
    requires(any<a, c>())
{
    return 3;
}

template <int N> struct Number {
    template <int M> static consteval bool is() { return M == N; }
    int set(int v)
        requires(is<1>())
    {
        return v;
    }
};

int main()
{
    InState<a> s;
    Number<1> n;
    return s.set(4) + s.get() + n.set(1) - 8;
}
