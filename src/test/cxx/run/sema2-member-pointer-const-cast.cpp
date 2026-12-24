/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.const.cast]/3, [expr.cast]/4: a pointer to data member cast away from const, alone and with a conversion to the class's base or derived class, whose offset it adjusts */
struct A {
    long first[4];
};
struct B {
    int x;
    int b;
    int a[3];
    int *p;
};
struct D : A, B {};

constexpr const int B::*to_const = &B::b;
constexpr int B::*to_plain = const_cast<int B::*>(to_const);
static_assert(to_plain == &B::b);
static_assert((int B::*)to_const == &B::b);

template <class T> int T::*plain(const int T::*m) {
    return const_cast<int T::*>(m);
}
template <class T>
concept Castable = requires(const int T::*m) { const_cast<int T::*>(m); };
static_assert(Castable<B>);

int D::*to_derived(const int B::*m) { return (int D::*)m; }
int B::*to_base(const int D::*m) { return (int B::*)m; }
int (B::*array(const int (B::*m)[3]))[3] { return const_cast<int (B::*)[3]>(m); }
int *B::*inner(const int *B::*m) { return const_cast<int *B::*>(m); }

int main() {
    D d{};
    d.*plain<B>(&B::b) = 3;
    if (d.b != 3)
        return 1;
    d.*to_derived(&B::b) = 4;
    if (d.b != 4)
        return 2;
    B &base = d;
    const int D::*of_derived = &D::b;
    base.*to_base(of_derived) = 5;
    if (d.b != 5)
        return 3;
    const int(B::*elements)[3] = &B::a;
    (d.*array(elements))[2] = 6;
    if (d.a[2] != 6)
        return 4;
    const int *B::*pointer = const_cast<const int *B::*>(&B::p);
    d.*inner(pointer) = &d.b;
    if (*d.p != 5)
        return 5;
    if (const_cast<int B::*>(static_cast<const int B::*>(nullptr)) != nullptr ||
        to_derived(nullptr) != nullptr)
        return 6;
    return 0;
}
