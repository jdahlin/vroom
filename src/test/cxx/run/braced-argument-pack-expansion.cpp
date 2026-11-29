/* [temp.variadic]/5, [temp.deduct.call]/1: a pack expansion in a braced
   argument deduced as std::initializer_list<T> (V8's DiscriminatedUnion:
   std::max({sizeof(Ts)...})) */
namespace std {
template <class E> class initializer_list {
    const E *first;
    unsigned long length;
public:
    const E *begin() const { return first; }
    const E *end() const { return first + length; }
};
}
template <class T> T biggest(std::initializer_list<T> l) {
    T m = 0;
    for (T x : l) if (x > m) m = x;
    return m;
}
template <class... Ts> int sizes() { return int(biggest({sizeof(Ts)...})); }
template <class... Ts> int plus1() { return int(biggest({alignof(Ts)..., sizeof(char) * 9})); }
struct B { double d[3]; };
int main() {
    if (sizes<char, B, int>() != 24) return 1;
    if (plus1<char, B>() != 9) return 2;
    if (biggest({1, 5, 2}) != 5) return 3;
    return 0;
}
