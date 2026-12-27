/* cxx-run-flags: -std=c++20 */
/* [ext:clang_type_traits], [impl.clang]: __is_convertible of or to an incomplete class is
   answered, not ill-formed (ICU's UnicodeString constructor) */
struct Incomplete;
struct View { View(const char *); View(Incomplete &&); };
struct Refers { Refers(const Incomplete &); };
struct Takes { template <class T> Takes(T); };
struct Number { Number(int); };
template <class From, class To> inline constexpr bool converts = __is_convertible(From, To);
static_assert(converts<Incomplete, View>);
static_assert(!converts<View, Incomplete>);
static_assert(!converts<Incomplete, void>);
static_assert(!converts<Incomplete, Incomplete>);
static_assert(!converts<Incomplete[], View>);
static_assert(converts<Incomplete, Refers>);
static_assert(!converts<Incomplete, Takes>);
static_assert(!converts<Incomplete, Number>);
static_assert(converts<Incomplete, const Incomplete &>);
static_assert(!converts<Incomplete, Incomplete &>);
static_assert(!converts<void, Incomplete> && !converts<void, Incomplete &&>);
static_assert(!__is_nothrow_convertible(Incomplete, View));

template <bool> struct Enable {};
template <> struct Enable<true> { using type = void; };
struct Text {
    Text(const char *) {}
    template <class S, class = typename Enable<converts<S, Number>>::type> Text(const S &) {}
};
int pick(const Text &) { return 1; }
int pick(Incomplete &) { return 2; }
int call(Incomplete &i) { return pick(i); }
struct Incomplete {};
int main()
{
    Incomplete i;
    return call(i) != 2 || pick("") != 1;
}
