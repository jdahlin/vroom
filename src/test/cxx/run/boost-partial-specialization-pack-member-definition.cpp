// Boost.Asio buffer.hpp: a static data member of a partial specialization
// over a pack, defined outside the class (the pack deduces as itself).
template <unsigned char... B> struct bytes {};
template <typename Bs, char... C> struct lit;
template <unsigned char... B>
struct lit<bytes<B...>> {
    static const unsigned long size = sizeof...(B);
    static const unsigned char data[sizeof...(B)];
};
template <unsigned char... B>
const unsigned char lit<bytes<B...>>::data[sizeof...(B)] = { B... };
int main() { return lit<bytes<3, 4>>::data[1] == 4 && lit<bytes<3, 4>>::size == 2 ? 0 : 1; }
