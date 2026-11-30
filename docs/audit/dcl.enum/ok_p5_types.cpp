template<class T, class U> constexpr bool same = false;
template<class T> constexpr bool same<T,T> = true;
enum E { a = 'x', b };
static_assert(same<decltype(a), E>);
enum class S { s }; static_assert(same<__underlying_type(S), int>);
enum F { f0 = 0x7fffffff, f1 }; static_assert(sizeof(F) == 8 || f1 == 0x80000000u);
