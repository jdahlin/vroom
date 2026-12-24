/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [over.match.class.deduct]/1: the aggregate deduction candidate of a
   designated-initializer-list, and of a class whose bases are a trailing pack
   (deduced by an earlier element, it may have more than the list) */
template <class T, class U> struct Pair {
    T first;
    U second;
};
Pair ab = {.first = 1, .second = 2.5};
static_assert(__is_same(decltype(ab), Pair<int, double>));
Pair misnamed = {.first = 1, .third = 2};

template <class... T> struct Types {};
template <class... T> struct Bases : Types<T...>, T... {};
struct X {};
struct Y {};
struct Z {};
struct W {};
Bases all = {Types<X, Y, Z>{}, {}, {}};
static_assert(__is_same(decltype(all), Bases<X, Y, Z>));
Bases some = {Types<X, Y, Z>{}, X{}, Y{}};
static_assert(__is_same(decltype(some), Bases<X, Y, Z>));
Bases other = {Types<X, Y, Z>{}, X{}, W{}};

/* [temp.arg.nontype]/1: a braced-init-list for a deduced class */
template <Pair p> constexpr int sum() { return p.first + p.second; }
static_assert(sum<{1, 2}>() == 3);
int none = sum<{1}>();
