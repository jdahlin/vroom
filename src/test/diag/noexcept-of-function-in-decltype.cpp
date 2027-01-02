/* diag-vxx-flags: -std=c++20 */
/* diag-mode: -fsyntax-only */
/* [except.spec]/13.1: the exception specification of the function that
   overload resolution selects is needed in an unevaluated operand too, where
   its instantiation may be ill-formed (Boost.PFR's tests of inherited
   aggregates); not that of a function that is not selected */
template <class T> constexpr bool large() { static_assert(sizeof(T) > 1, "too small"); return true; }
struct Empty {};
struct Small { char c; };
struct Other { char c; };
struct Last { char c; };
struct Aggregate { Empty e; int i; };
struct Any { template <class T> operator T &() const noexcept(large<T>()); };
template <class T> void free_function(T) noexcept(large<T>());
struct Object { template <class T> void member(T) noexcept(large<T>()); };
template <class T> int chosen(T, int) noexcept;
template <class T> int chosen(T, ...) noexcept(large<T>());
using A = decltype(Aggregate{Any(), 1});
using B = decltype(free_function(Small()));
using C = decltype(Object().member(Other()));
using D = decltype(chosen(Last(), 1));
