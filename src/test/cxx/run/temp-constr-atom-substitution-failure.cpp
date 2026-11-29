/* [temp.constr.atomic]/3, [temp.constr.normal]/1.4: an argument of a
   concept-id that does not substitute (no member `type`) makes the atomic
   constraints that use that parameter not satisfied, not the program
   ill-formed; the other atomic constraints of the concept are checked */
template <class...> struct CR {};
template <class... T> using CRT = typename CR<T...>::type;
template <class T> struct CR<T, T> {
    using type = T;
};

template <class A, class B> concept Same = __is_same(A, B);
template <class A, class B> concept D = Same<CRT<A, B>, A> && Same<A, A>;
template <class A, class B> concept N = !Same<CRT<A, B>, A>;

static_assert(D<int, int>);
static_assert(!D<int, long>);
static_assert(!N<int, long>);
static_assert(!N<int, int>);

/* clang's SemaTemplate/concepts.cpp GH61811: Void<void> is satisfied
   though A42<void&> does not substitute */
template <class T> struct A {
    static const int x = 42;
};
template <class Ta> concept A42 = A<Ta>::x == 42;
template <class Tv> concept Void = __is_same(Tv, void);
template <class Tb, class Ub> concept A42b = Void<Tb> || A42<Ub>;
template <class Tc> concept R42c = A42b<Tc, Tc &>;
static_assert(R42c<void>);
static_assert(R42c<int>);
template <class Tb, class Ub> concept A42c = A42<Ub> || Void<Tb>;
template <class Tc> concept R42d = A42c<Tc, Tc &>;
static_assert(R42d<void>);

int main() { return 0; }
