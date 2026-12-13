/* cxx-run-xfail: x86-64 -O0 symbols differ from clang's (TODO.md: C++ x86-64 -O0 symbol attributes) */
/* cxx-run-xfail-levels: 0 */
// [temp.static]/1: a static data member of a class template defined outside
// it with GNU attributes after the declarator-id (cppgc's GCInfoTrait).
struct Info { int a; };
template <class T> struct Trait {
  static const Info info;
};
template <class T>
const Info Trait<T>::info __attribute__((section("cppgc_gc_info"), used)) = {int(sizeof(T))};
int main() { return Trait<int>::info.a == 4 ? 0 : 1; }
