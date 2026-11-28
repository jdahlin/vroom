/* [temp.constr.atomic]/3, [temp.constr.normal]/1.4: a concept-id whose
   arguments do not substitute (no member `type`) makes the atomic
   constraint that holds it not satisfied, not the program ill-formed */
template <class...> struct CR;
template <class... T> using CRT = typename CR<T...>::type;
template <class T, class U> struct CR<T, U> {};
template <class T> struct CR<T, T> {
    using type = T;
};

template <class A, class B> concept Same = __is_same(A, B);
template <class A, class B> concept D = Same<CRT<A, B>, A>;
template <class A, class B> concept N = !Same<CRT<A, B>, A>;

static_assert(D<int, int>);
static_assert(!D<int, long>);
static_assert(!N<int, long>);
static_assert(!N<int, int>);

int main() { return 0; }
