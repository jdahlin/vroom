// Boost container_hash/detail/hash_integral.hpp: a non-type template parameter
// named like a class template (is_unsigned = is_unsigned<T>::value): in its own
// default the name is still the template ([basic.scope.pdecl]/9).
// EXPECT: pass
template<class T> struct is_u { static const bool value = true; };
template<class T> struct is_unsigned2 { static const bool value = true; };
template<class T, bool b = (sizeof(T) > 4), bool is_unsigned2 = is_unsigned2<T>::value>
struct impl;
template<class T, bool u> struct impl<T, false, u> { static int fn(T v) { return 1; } };
template<class T, bool u> struct impl<T, true, u> { static int fn(T v) { return 2; } };
template<class T> int hv(T v) { return impl<T>::fn(v); }
int main() { return hv(1) == 1 ? 0 : 1; }
