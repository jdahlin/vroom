/* [impl.clang]: `__builtin_constant_p(e) ? e : e` folds e, a reinterpret_cast
   of a glvalue too (Boost.HOF's BOOST_HOF_CONST_FOLD) */
struct Three {
    constexpr int operator()() const
    {
        return 3;
    }
};
template <class T> struct Storage {
    static constexpr int value = 0;
};
template <class F> constexpr const F &fold()
{
    return __builtin_constant_p(
               reinterpret_cast<const F &>(Storage<F>::value))
               ? reinterpret_cast<const F &>(Storage<F>::value)
               : reinterpret_cast<const F &>(Storage<F>::value);
}
constexpr const Three &three = fold<Three>();

int main()
{
    if (three() != 3)
        return 1;
    if (&three != reinterpret_cast<const Three *>(&Storage<Three>::value))
        return 2;
    return 0;
}
