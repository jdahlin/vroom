/* [temp.over.link]/5: an alias template given is_enum<T>, T::value in one and
   !T::value in the other: two templates, not one declared twice */
/* cxx-run-flags: -std=c++14 */
template <bool> struct enable_if;
template <> struct enable_if<true> { using type = int; };
template <class T> struct is_enum { static constexpr bool value = __is_enum(T); };
template <class T> using EnableIf = typename enable_if<T::value>::type;
template <class T> using DisableIf = typename enable_if<!T::value>::type;
template <class T> EnableIf<is_enum<T>> f() { return 1; }
template <class T> DisableIf<is_enum<T>> f() { return 2; }
enum E { e };

/* [class.copy.assign]/4: a class with a copy constructor or a destructor of
   the user's has no move assignment to be trivial or not to throw */
struct Copied { Copied(const Copied &); };
struct Destroyed { ~Destroyed(); };
struct Assigned { int x; };
static_assert(!__has_nothrow_move_assign(Copied), "");
static_assert(!__has_trivial_move_assign(Destroyed), "");
static_assert(!__has_nothrow_move_assign(Destroyed), "");
static_assert(__has_nothrow_move_assign(Assigned), "");

int main() { return !(f<E>() == 1 && f<int>() == 2); }
