// the deprecated GNU traits __has_trivial_* and __has_nothrow_* (clang's values, also of classes with their own special members)
struct A{};
struct G{ A b; int x; };
struct M{ M(); M(int); };
struct N{ N() noexcept; N(int); };
struct F{ A a; int arr[4]; };
#define Y(t) static_assert(__has_trivial_move_constructor(t) && __has_trivial_move_assign(t) && __has_nothrow_copy(t) && __has_nothrow_assign(t) && __has_nothrow_move_assign(t));
Y(A) Y(G) Y(F) Y(int) Y(int[3]) Y(A[2]) Y(int*)
static_assert(__has_nothrow_constructor(A) && __has_nothrow_constructor(int) && __has_nothrow_constructor(A[2]));
static_assert(!__has_nothrow_assign(const int) && !__has_nothrow_assign(const A));
static_assert(__has_nothrow_move_assign(const int) && __has_nothrow_move_assign(const A));
static_assert(__has_nothrow_copy(const A) && __has_trivial_move_constructor(N));
struct DefNoCopy{ DefNoCopy() = default; DefNoCopy(const DefNoCopy&) = delete; };
static_assert(__has_trivial_move_constructor(DefNoCopy) && __has_trivial_move_assign(DefNoCopy));
struct DefCopy{ DefCopy(const DefCopy&) = default; };
static_assert(!__has_trivial_constructor(DefCopy) && !__is_trivial(DefCopy) && !__is_pod(DefCopy));
struct Variadic{ Variadic(...) = delete; };
static_assert(!__has_trivial_constructor(Variadic));
struct TNT{ TNT &operator=(const TNT &) = default; TNT &operator=(TNT &); };
static_assert(!__has_trivial_assign(TNT) && !__is_assignable(TNT, volatile TNT &));
struct Fwd{ Fwd &operator=(const Fwd &) = default; template<typename U> Fwd &operator=(U &&); };
struct UseFwd{ Fwd f; };
static_assert(__is_trivially_assignable(UseFwd, const UseFwd &) && !__is_trivially_assignable(UseFwd, UseFwd &&));
