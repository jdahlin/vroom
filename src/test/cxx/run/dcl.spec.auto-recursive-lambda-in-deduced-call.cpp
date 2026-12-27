/* [dcl.spec.auto]/11: a local lambda's operator() that calls the function of
   deduced return type calling it: instantiated once that one is, so the
   program is well-formed */
template <typename F> struct Recursive {
    template <typename... Args> auto operator()(Args &&...args) const
    {
        return fn(*this, args...);
    }
    F fn;
};
template <typename F> Recursive(F) -> Recursive<F>;

int main()
{
    int calls = 0;
    int sum = Recursive{[&](auto &self, int n) -> int {
        calls++;
        if (!n)
            return 0;
        return n + self(n - 1);
    }}(4);
    if (sum != 10)
        return 1;
    if (calls != 5)
        return 2;
    return 0;
}
