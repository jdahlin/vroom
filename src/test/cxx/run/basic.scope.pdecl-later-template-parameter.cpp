/* cxx-run-flags: -std=c++20 */
// [basic.scope.pdecl]/12: a default argument that names a later parameter's
// name names what is outside, a template (WTF::UncheckedKeyHashMap) or a type.
template <class T> struct Traits {
    static constexpr int value = 1;
};
struct Table {
    static constexpr int value = 2;
};
struct Named {
    static constexpr int value = 4;
};
template <class K, class T, class U, class V> struct Map {
    static constexpr int value = T::value + 10 * U::value + 100 * V::value;
};
template <class K, class T = Traits<K>, class U = Named, class Named = Table,
          class Traits = Table>
using Alias = Map<K, T, U, Named>;
template <class K, class T = Traits<K>, class Traits = Table> struct Direct {
    static constexpr int value = T::value + 10 * Traits::value;
};
static_assert(Alias<int>::value == 241);
static_assert(Direct<int>::value == 21);
int main() { return Alias<int, Table>::value - 242; }
