/* [class.temporary]/6: a temporary a static object extends is one object: a copy of the reference or initializer_list
   that names it, in another constant object too, has its address */
namespace std { template <class E> struct initializer_list { const E *first; decltype(sizeof 0) count; }; }
struct Part { int a; };
template <int C> struct W { static constexpr auto parts = {Part{C}, Part{2}, Part{3}}; };
static constexpr auto w1 = W<7>::parts;
static std::initializer_list<Part> w2 = W<7>::parts;
int f(int i) { return i; }
struct R { const int &r; };
inline R shared{f(4)};
constexpr const int &one = 5; constexpr const int *p1 = &one;
int main() { return w1.first == W<7>::parts.first && w2.first == w1.first && w1.first[2].a == 3 && shared.r == 4 && p1 == &one ? 0 : 1; }
