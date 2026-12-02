/* cxx-run-flags: -std=c++20 */
/* [abi:expressions]: a trailing requires-clause naming Traits<Class>::template Member<Obj>::value: Qsr8v_traitsIS9_E29implicitly_constructible_fromIS6_EE5value (V8 turboshaft AssemblerOpInterface::LoadField). */
template <class T> struct v_traits { template <class U> struct implicitly_constructible_from { static constexpr bool value = true; }; };
template <class T> struct V {};
template <class C, class T> struct FA {};
struct Iface {
  template <typename Obj, typename Class, typename T>
  V<T> LoadField(V<Obj> object, const FA<Class, T> &field)
    requires v_traits<Class>::template implicitly_constructible_from<Obj>::value {
    return V<T>{};
  }
};
struct X {}; struct Y {};
V<Y> g(Iface &i, V<X> o, FA<X, Y> f) { return i.LoadField(o, f); }
int main() { Iface i; FA<X, Y> f; V<X> o; (void)g(i, o, f); return 0; }
