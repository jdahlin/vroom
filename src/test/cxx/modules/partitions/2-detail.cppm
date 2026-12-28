module;
int of_the_fragment();
module store:detail;
import :types;
int total(const Item &i) { return i.price + tax(i.price); }
// [basic.scope.namespace]/2: seen in the module's other units, as any name after the module-declaration, though
// [module.unit]/7 leaves these to the global module
extern "C++" {
namespace shop {
inline int half(int price) { return price / 2; }
inline constexpr int most = 40;
int rounded(int price);
}
}
extern "C" int store_c_name(int);
