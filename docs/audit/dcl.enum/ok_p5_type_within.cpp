template<class T, class U> constexpr bool same = false;
template<class T> constexpr bool same<T,T> = true;
enum E { a = 'c', b = sizeof(a), c = same<decltype(a), char> };
static_assert(c == 1 && b == 1);
