/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: concepts ([temp.concept]), concept-ids ([temp.names]/8),
   type-constraints ([temp.param]/4), requires-clauses and trailing ones
   ([temp.constr.decl]/3), satisfaction ([temp.constr.constr]) choosing
   among function templates ([temp.deduct]/5), variable templates
   ([temp.inst]/7) and dependent static_asserts ([temp.res]/8); the
   specializations' names encode their constraints as clang's do
   ([impl.clang]: Tk, Q, sr, st, u) */
template <class T, class U> inline constexpr bool same_v = __is_same(T, U);
template <class T> constexpr int twice_size = sizeof(T) * 2;
template <class T, class U> concept same_as = same_v<T, U>;
template <class T> concept integral = __is_integral(T);
template <class T> concept floating = __is_floating_point(T);
template <class T> concept small = sizeof(T) <= 2;
template <class T> concept small_integral = integral<T> && small<T>;
template <class T> concept has_type = sizeof(typename T::type) > 0;
struct S {
    using type = int;
};
static_assert(same_as<int, int> && !same_as<int, long>);
static_assert(small_integral<short> && !small_integral<int> &&
              !small_integral<double>);
static_assert(has_type<S> && !has_type<int>);
static_assert(twice_size<short> == 4);

template <integral T> int kind(T) { return 1; }
template <floating T> int kind(T) { return 2; }
template <class T>
    requires(sizeof(T) == 1)
int one(T)
{
    return 3;
}
template <class T> int pick(T) requires integral<T> { return 4; }
template <class T> int pick(T) requires(!integral<T>) { return 5; }
template <class T> int declared(T) requires integral<T>;
template <class T> int declared(T x) requires integral<T> { return x; }
template <same_as<int> T> int only_int(T x) { return x; }
template <class T>
    requires integral<T>
struct Box {
    T value;
};
template <class T> int checked(T x)
{
    static_assert(same_v<T, int>, "int");
    return x + twice_size<T>;
}
template <class T> int small_or_not() { return small_integral<T> ? 1 : 2; }
namespace lib {
template <class T> concept number = __is_arithmetic(T);
}
template <class T, int N> concept fits = sizeof(T) <= N;
template <lib::number T> int qualified(T) { return 1; }
template <class T> int written(T) requires lib::number<T> || (!integral<T*>)
{
    return 2;
}
template <fits<8> T> int fitting(T) { return 3; }
template <class T>
    requires(sizeof(T) > 2) && __is_integral(T)
int measured(T)
{
    return 4;
}
template <class T> int always(T) requires true { return 5; }

int main()
{
    Box<int> box{6};
    if (kind(1) != 1 || kind(2.0) != 2 || one('c') != 3)
        return 1;
    if (pick(1) != 4 || pick(1.0) != 5 || declared(7) != 7)
        return 2;
    if (only_int(8) != 8 || box.value != 6 || checked(1) != 9)
        return 3;
    if (small_or_not<char>() != 1 || small_or_not<long>() != 2)
        return 4;
    if (qualified(1) + written(1) + fitting(1) + measured(1) + always(1) != 15)
        return 5;
    return 0;
}
