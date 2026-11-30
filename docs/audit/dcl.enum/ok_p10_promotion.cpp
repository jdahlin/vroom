template<class T, class U> constexpr bool same = false;
template<class T> constexpr bool same<T,T> = true;
enum E : unsigned char { e }; static_assert(same<decltype(+e), int>);
enum F { f = 0x80000000u }; static_assert(same<decltype(+f), unsigned>);
enum G : long long { g }; static_assert(same<decltype(+g), long long>);
