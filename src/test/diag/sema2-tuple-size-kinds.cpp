/* diag-vxx-flags: -std=c++26 */
/* [dcl.struct.bind]/4: std::tuple_size<E>::value, of the cv-qualified E; an enumerator, a function or a type */
namespace std {
template <class T> struct tuple_size;
template <unsigned long I, class T> struct tuple_element;
}
struct Function {};
template <> struct std::tuple_size<Function> { void value(); };
struct OfConst { int m, n; };
template <> struct std::tuple_size<const OfConst> { static constexpr int value = 1; };
template <> struct std::tuple_element<0, const OfConst> { using type = int; };
template <unsigned long I> int get(const OfConst &);
struct TypeName {};
template <> struct std::tuple_size<TypeName> { using value = int; };
struct Enumerated {};
template <> struct std::tuple_size<Enumerated> { enum { value = 0 }; };
template <class = void> void packs() {
  const auto [... constant] = Function{};
  static_assert(sizeof...(constant) == 0);
  const auto [... one] = OfConst{};
  static_assert(sizeof...(one) == 1);
  auto [... two] = OfConst{};
  static_assert(sizeof...(two) == 2);
  auto [... none] = Enumerated{};
  static_assert(sizeof...(none) == 0);
}
template void packs<>();
template <class = void> void function() { auto [... p] = Function{}; }
template void function<>();
template <class = void> void type_name() { auto [... p] = TypeName{}; }
template void type_name<>();
static_assert(__builtin_structured_binding_size(const OfConst) == 2);
