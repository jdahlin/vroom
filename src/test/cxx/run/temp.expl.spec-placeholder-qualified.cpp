/* [temp.expl.spec]/2, [dcl.spec.auto]: template<> auto N::f<tag>(), specializations of a deduced return type */
extern "C" int printf(const char*,...);
namespace Qt { template <class T> constexpr auto create() { return 1; } constexpr int g = 0; struct O { template <class T> static constexpr auto mk(); template <class T> static constexpr int mk2(); }; }
namespace { struct tag {}; struct tag2 {}; }
template <> constexpr inline auto Qt::create<tag>() { struct L { int a, b; } l{2, 3}; return l; }
template <> constexpr inline auto Qt::O::mk<tag>() { struct L { int a, b; } l{4, 5}; return l; }
static constexpr auto d = Qt::create<tag>(); static constexpr auto e = Qt::O::mk<tag>();
int main() { printf("%d %d %d\n", d.b, e.a, Qt::create<tag2>()); }
