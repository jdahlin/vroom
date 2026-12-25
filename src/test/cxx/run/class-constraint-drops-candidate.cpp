/* [temp.names]/7, [temp.deduct]/8: a class template named in a return type or a deduction guide with
   arguments that do not satisfy its constraints drops the candidate. */
template<class T> concept number = __is_arithmetic(T);
template<class T>
    requires number<T>
struct clamped {
    T value;
    constexpr clamped() : value(0) {}
    template<class S> constexpr clamped(const clamped<S> &from) : value(from.value) {}
    template<class S>
        requires number<S>
    constexpr clamped(S from) : value(from) {}
};
template<class T> clamped(T) -> clamped<T>;
struct other {};
template<class T> clamped<T> make(T) { return clamped<T>(); }
int make(...) { return 7; }

int main()
{
    clamped<long> a(5);
    clamped b(a);
    clamped c = a;
    clamped d(3);
    if (!__is_same(decltype(b), clamped<long>) || !__is_same(decltype(c), clamped<long>) ||
        !__is_same(decltype(d), clamped<int>))
        return 1;
    if (make(other()) != 7)
        return 2;
    return b.value + c.value + d.value - 13;
}
