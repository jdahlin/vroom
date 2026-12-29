module;
int of_the_fragment();
// [cpp.module]: a directive after a macro that is replaced by nothing, as the end of a libc++ header
#define NOTHING
#define NONE_OF(x)
NOTHING
module store:detail;
NONE_OF(1)
import :types;
int total(const Item &i) { return i.price + tax(i.price); }
// [basic.scope.namespace]/2: seen in the module's other units, as any name after the module-declaration, though
// [module.unit]/7 leaves these to the global module
// (the header :types has read as well, but not for its importers)
extern "C++" {
#include "money.h"
namespace shop {
inline int half(int price) { return price / 2; }
inline constexpr int most = 40;
int rounded(int price);
}
}
extern "C" int store_c_name(int);
