/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang] the default arguments of a constructor chosen are
   instantiated though it is not accessible: an error in one, outside the
   immediate context, is no substitution failure */
template <class T> struct Member { T t; };
class Hidden {
  template <class T = void> Hidden(int, Member<T> = {});
};
template <class T> auto f(int) -> decltype(static_cast<T>(1));
template <class T> int f(...);
static_assert(__is_same(decltype(f<Hidden>(0)), int));
