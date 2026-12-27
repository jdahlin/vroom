/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* [temp.pre]/7: a class template named as something else of its scope */
int D;
template <typename T> struct D {
};
void f();
template <typename T> struct f {
};
struct S {
    int D;
    template <typename T> struct D {
    };
};
