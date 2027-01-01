// [expr.prim.lambda.capture]/7: a lambda-expression captures what is named in
// its body.  A constexpr variable that an alias declared in front of it has for
// a template argument is not: with any capture-default, in a generic lambda's
// instantiation, whose closure type is complete, as in another's body.
// std: c++20
struct Range {
    int low, high;
};
template <auto range, class V> struct Length {
    V value;
    static constexpr int high = range.high;
};
template <class F> auto call(F f)
{
    return f(2);
}
constexpr Range merge(Range a, Range b)
{
    return {a.low, b.high};
}

template <auto a, auto b, class V> int sum(V v)
{
    constexpr auto merged = merge(a, b);
    using Result = Length<merged, V>;

    auto generic = call([&](auto x) -> Result { return Result{v + x}; });
    auto copying = call([=](auto x) { return Result{v + x}; });
    auto plain = call([&](int x) { return Result{v + x}; });
    auto none = call([](auto x) { return Result{x}; });
    auto none_plain = call([](int x) { return Result{x}; });
    auto nested = call([&](auto x) {
        return call([&](auto y) { return Result{v + x + y}; });
    });
    auto uncaptured = [&](int x) { return Result{x}; };
    static_assert(sizeof(uncaptured) == 1);

    /* (named in the body it is captured where it is odr-used) */
    int referred = call([&](auto x) {
        const Range &r = merged;
        return r.high + x;
    });

    if (generic.value != 3 || copying.value != 3 || plain.value != 3)
        return 1;
    if (none.value != 2 || none_plain.value != 2 || nested.value != 5)
        return 2;
    if (generic.high != 7 || nested.high != 7 || uncaptured(1).high != 7)
        return 3;
    return referred == 9 ? 0 : 4;
}

int main()
{
    return sum<Range{0, 3}, Range{1, 7}>(1);
}
