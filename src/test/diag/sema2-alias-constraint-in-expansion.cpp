/* diag-vxx-flags: -std=c++20  */
/* [temp.names]/7, [temp.variadic]/7: a constrained alias in the pattern of a fold or an expansion is checked
   for each element, and not for none (a, c). */
template<class T> concept integral = __is_integral(T);
template<class T> requires integral<T> using id = T;
template<class A, class B> inline constexpr bool same = __is_same(A, B);
template<class U, class... T> struct each { static constexpr bool own = (same<id<T>, T> && ...); };
template<class U, class... T> struct other { static constexpr bool own = (same<id<U>, T> && ...); };
bool a = each<float>::own;
bool b = each<float, int, float>::own;
bool c = other<float>::own;
bool d = other<float, float>::own;
