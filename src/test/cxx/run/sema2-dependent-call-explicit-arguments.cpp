/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.arg.explicit]: explicit template arguments of a dependent call
   are converted by each candidate by itself, whatever the declarations'
   order; an address of a template-id converts them the same way. */

namespace first {
template <class X, class T> constexpr int f(T **) { return 8; }
template <int N, class T> constexpr int f(T *) { return 2; }
template <auto N, class T> constexpr int f(T) { return sizeof(N); }
} // namespace first

namespace second {
template <class X, class T> constexpr int f(T **) { return 8; }
template <auto N, class T> constexpr int f(T) { return sizeof(N); }
template <int N, class T> constexpr int f(T *) { return 2; }
} // namespace second

template <class T> constexpr int g1(T x) { return first::f<true>(x); }
template <class T> constexpr int g2(T x) { return second::f<true>(x); }

/* (argument-dependent lookup finds them) */
namespace found {
struct S {};
template <auto N, class T> constexpr int h(T) { return sizeof(N); }
} // namespace found

template <int N, class T> constexpr int h(T *) { return 2; }
template <class T> constexpr int g3(T x) { return h<true>(x); }

static_assert(g1(0) == 1);
static_assert(g2(0) == 1);
static_assert(g3(found::S{}) == 1);

/* (a dependent explicit argument) */
template <bool B, class T> constexpr int g4(T x) { return first::f<B>(x); }
static_assert(g4<true>(0) == 1);

template <class T> int addressed()
{
    int (*p)(T) = &first::f<true>;
    int (*q)(T) = &second::f<true>;
    return p(T()) + q(T());
}

/* (an injected-class-name as a template template argument) */
template <template <class> class C> constexpr int named() { return 3; }
template <class T> struct Self {
    static constexpr int get() { return named<Self>(); }
};

int main()
{
    int (*p)(int) = &first::f<true>;
    int (*q)(int) = &second::f<true>;
    if (p(0) != 1 || q(0) != 1)
        return 1;
    if (addressed<int>() != 2)
        return 2;
    if (g1(0) != 1 || g2(0) != 1 || g3(found::S{}) != 1)
        return 3;
    if (Self<int>::get() != 3)
        return 4;
    return 0;
}
