/* cxx-run-flags: -std=c++20 */
// [temp.dep.type]/9: lam<int> depends on nothing, so lam<int>::fn<> needs no
// `template` keyword (boost mp11's mp_lambda<int>::fn<>).
template<class T> struct impl;
template<class T> using lam = typename impl<T>::type;
template<class T> struct Q { template<class... U> using fn = T; };
template<class T> struct impl { using type = Q<T>; };
template<class A, class B> struct same { static const bool value = false; };
template<class A> struct same<A, A> { static const bool value = true; };
static_assert(same<lam<int>::fn<>, int>::value);
static_assert(same<lam<int>::fn<void>, int>::value);
int main() { return 0; }
