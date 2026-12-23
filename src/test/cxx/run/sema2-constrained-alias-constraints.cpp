/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.names]/7, [temp.constr.atomic]/3: a constrained alias
   template inside a constraint: an unsatisfied one is "not satisfied" in
   each atomic constraint and requirement that uses it */
template <class T> concept Small = sizeof(T) <= 4;
template <Small T> using S = T;
template <class T> constexpr bool yes = true;
template <class A, class B> concept Same = __is_same_as(A, B);

template <class T> concept Type = requires { typename S<T>; };
template <class T> concept Parameter = requires(S<T> *p) { p; };
template <class T>
concept Returned = requires(T t) { { t } -> Same<S<T> &>; };
template <class T> concept Atom = yes<S<T>>;
template <class T> concept Negated = !yes<S<T>>;
template <class T> concept Argument = Small<S<T>>;
template <class T> concept Either = yes<S<T>> || sizeof(T) > 4;
template <class T> concept Nested = requires { requires yes<S<T>> || true; };

template <class T> requires yes<S<T>> int clause(T *) { return 1; }
template <class T> int clause(void *) { return 2; }

static_assert(Type<int> && !Type<long double>);
static_assert(Parameter<int> && !Parameter<long double>);
static_assert(Returned<int> && !Returned<long double>);
static_assert(Atom<int> && !Atom<long double>);
static_assert(!Negated<int> && !Negated<long double>);
static_assert(Argument<int> && !Argument<long double>);
static_assert(Either<int> && Either<long double>);
static_assert(Nested<int> && Nested<long double>);

int main()
{
    int i = 0;
    long double d = 0;
    return !(clause<int>(&i) == 1 && clause<long double>(&d) == 2);
}
