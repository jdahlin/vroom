// [enum.udecl]/2, /3: using enum adds the enumerators to a class, block or
// namespace scope; with a nested-name-specifier too.
enum class fruit { orange, apple };
namespace n {
enum class color { red = 5, green };
}
struct S {
    enum class id : int { other = 1, unknown = 2 };
    using enum id;
    using enum fruit;
    static int f() { return int(unknown) + int(apple); }
    int g() { return int(other); }
};
template <class T> struct U {
    using enum n::color;
    static int f() { return int(green); }
};
struct D : S {
    static int h() { return int(apple) + int(unknown); }
};
int main() {
    using enum n::color;
    S s;
    if (S::f() != 3 || s.g() != 1)
        return 1;
    if (int(s.orange) != 0 || int(S::apple) != 1)
        return 2;
    if (int(s.other) != 1 || int(S::unknown) != 2)
        return 3;
    if (U<int>::f() != 6 || int(U<int>::red) != 5)
        return 4;
    if (D::h() != 3 || int(D::orange) != 0)
        return 5;
    S::id x = S::other;
    switch (x) {
    case S::other:
        break;
    case S::unknown:
        return 6;
    }
    return int(red) != 5 || int(green) != 6;
}
