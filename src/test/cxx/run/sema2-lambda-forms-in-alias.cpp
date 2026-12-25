/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.alias]/2: "When a template-id refers to the specialization of an alias
   template, it is equivalent to the associated type obtained by substitution
   of its template-arguments for the template-parameters in the
   defining-type-id of the alias template."  A lambda-expression in one, in a
   requires-expression or a decltype, of every form that names the alias's
   parameters or its own; the alias named with known arguments and with one's
   or both of two templates' parameters, in either order; in a data member, a
   base, a body, a variable template's initializer and a signature.  (clang's
   constrained lambdas take the outer template's argument for the alias's:
   [temp.constr.decl] says nothing of that, and GCC's are as here) */
template <bool B> struct Is {
    static constexpr bool value = B;
};
template <class T> struct Type {
    static constexpr bool value = true;
};
template <class T> concept Big = sizeof(T) > 1;
struct Empty {};
template <class T> T &make();
int failed;

#define FORM(NAME, HOLDS, RESULT, ...)                                         \
    namespace NAME                                                             \
    {                                                                          \
    template <class P, class Q> constexpr bool holds = HOLDS;                  \
    template <class P, class Q>                                                \
    using A = Is<requires(P p) { __VA_ARGS__; }>;                              \
    template <class P, class Q> using D = Type<decltype(__VA_ARGS__)>;         \
    template <class P, class Q> using R = Type<RESULT>;                        \
    template <class T> struct O {                                              \
        template <class U> struct Members {                                    \
            A<int, char> known;                                                \
            A<T, T> tt;                                                        \
            A<U, U> uu;                                                        \
            A<T, U> tu;                                                        \
            A<U, T> ut;                                                        \
            A<T, int> ti;                                                      \
            A<int, U> iu;                                                      \
        };                                                                     \
        template <class U> struct Base : A<U, T> {};                           \
        template <class U> static constexpr bool variable = A<T, U>::value;    \
        template <class U> static A<U, T> signature(U, A<T, U>, A<T, T>)       \
        {                                                                      \
            return {};                                                         \
        }                                                                      \
        template <class U> static bool body()                                  \
        {                                                                      \
            using M = Members<U>;                                              \
            return decltype(M::known)::value == holds<int, char> &&            \
                   decltype(M::tt)::value == holds<T, T> &&                    \
                   decltype(M::uu)::value == holds<U, U> &&                    \
                   decltype(M::tu)::value == holds<T, U> &&                    \
                   decltype(M::ut)::value == holds<U, T> &&                    \
                   decltype(M::ti)::value == holds<T, int> &&                  \
                   decltype(M::iu)::value == holds<int, U> &&                  \
                   Base<U>::value == holds<U, T> &&                            \
                   variable<U> == holds<T, U> &&                               \
                   A<int, char>::value == holds<int, char> &&                  \
                   A<U, T>::value == holds<U, T> &&                            \
                   signature(U(), A<T, U>(), A<T, T>()).value == holds<U, T>;  \
        }                                                                      \
        template <class U> static bool results()                               \
        {                                                                      \
            if constexpr (holds<T, U> && holds<U, T>)                          \
                return __is_same(D<T, U>, R<T, U>) &&                          \
                       __is_same(D<U, T>, R<U, T>);                            \
            return true;                                                       \
        }                                                                      \
    };                                                                         \
    template <class T, class U> void check()                                   \
    {                                                                          \
        failed += !O<T>::template body<U>();                                   \
        failed += !O<T>::template results<U>();                                \
    }                                                                          \
    void all()                                                                 \
    {                                                                          \
        check<int, int>();                                                     \
        check<int, char>();                                                    \
        check<char, int>();                                                    \
        check<Empty, int>();                                                   \
        check<short, Empty>();                                                 \
    }                                                                          \
    }

FORM(plain, (true), P, [](P a) { return a; }(make<P>()))
FORM(plain_q, (true), Q, [](P) { return Q(); }(make<P>()))
FORM(generic, (true), P, [](auto a) { return a; }(make<P>()))
FORM(generic_q, (true), Q, [](auto) { return Q(); }(make<P>()))
FORM(parameter, (true), P, []<class X>(X *, Q) { return X(); }(&make<P>(), Q()))
FORM(constrained, (Big<P>), P, [](Big auto a) { return a; }(make<P>()))
FORM(constrained_q, (Big<Q>), P, [](auto a) requires Big<Q> { return a; }(make<P>()))
FORM(constrained_pq, (sizeof(P) == sizeof(Q)), P, []<class X>(X a) requires(sizeof(X) == sizeof(Q)) { return a; }(make<P>()))
FORM(default_argument, (true), P, []<class X>(X, X b = X()) { return b; }(make<P>()))
FORM(default_argument_q, (true), Q, [](auto, Q b = Q()) { return b; }(make<P>()))
FORM(default_argument_plain, (true), Q, [](P, Q b = Q()) { return b; }(make<P>()))
FORM(default_template_argument, (true), Q, []<class X, class Y = Q>(X) { return Y(); }(make<P>()))
FORM(default_of_earlier, (true), P, []<class X, class Y = X>(X, Y b = Y()) { return b; }(make<P>()))
FORM(default_value, (Big<Q>), P, []<class X, int N = sizeof(Q)>(X a) requires(N > 1) { return a; }(make<P>()))
FORM(nested, (true), P, [](auto a) { return [](auto b) { return b; }(a); }(make<P>()))
FORM(nested_q, (true), Q, [](auto a) { return [a](auto) { return Q(); }(a); }(make<P>()))
FORM(pack, (true), decltype(sizeof(0)), []<class... X>(X... a) requires(sizeof...(X) == 2) { return sizeof...(a); }(make<P>(), Q()))
FORM(capture, (true), Q, [k = Q()](auto) { return k; }(make<P>()))
FORM(specified, (sizeof(P) >= 1), P, [](auto a, Q = Q()) noexcept(sizeof(Q) > 1) { return a; }(make<P>()))

int main()
{
    plain::all();
    plain_q::all();
    generic::all();
    generic_q::all();
    parameter::all();
    constrained::all();
    constrained_q::all();
    constrained_pq::all();
    default_argument::all();
    default_argument_q::all();
    default_argument_plain::all();
    default_template_argument::all();
    default_of_earlier::all();
    default_value::all();
    nested::all();
    nested_q::all();
    pack::all();
    capture::all();
    specified::all();
    return failed;
}
