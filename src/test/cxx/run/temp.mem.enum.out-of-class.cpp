// [temp.mem.enum]/1: a member enumeration of a class template defined
// outside it, instantiated with each specialization
template <class T> struct Priv {
    enum class E : T;
    enum U : int;
    E last;
};

Priv<char> before;

template <class T> enum class Priv<T>::E : T { c = 5, d = sizeof(T) };
template <class T> enum Priv<T>::U : int { u = sizeof(T) + 1 };

struct Outer {
    template <int N> struct In {
        enum class E;
    };
};
template <int N> enum class Outer::In<N>::E { first = N, second };

namespace n
{
template <int N> struct In {
    enum E : int;
};
} // namespace n
template <int N> enum n::In<N>::E : int { third = N + 2 };

int main()
{
    before.last = Priv<char>::E::c;
    if (static_cast<int>(before.last) != 5)
        return 1;
    if (static_cast<int>(Priv<int>::E::d) != 4)
        return 2;
    if (Priv<short>::u != 3 || Priv<short>::U::u != 3)
        return 3;
    if (static_cast<int>(Outer::In<7>::E::second) != 8)
        return 4;
    if (n::In<3>::third != 5)
        return 5;
    return 0;
}
