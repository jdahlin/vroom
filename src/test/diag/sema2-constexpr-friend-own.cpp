/* diag-vxx-flags: -std=c++20  -fsyntax-only */
/* [dcl.constexpr]/1, [impl.clang]: a function template's specialization has
   the constexpr or consteval of its friend declaration, as it has that of an
   explicit specialization, which a friend declaration repeats */
template <class T> constexpr int f(T) { return 4; }
template <class T> int g(T) { return 5; }
template <class T> constexpr int h(T) { return 6; }
template <> constexpr int h<int>(int) { return 7; }
template <class T> consteval int i(T) { return 8; }
template <class T> constexpr int j(T) { return 9; }
struct X {};
class A {
    friend int f<X>(X);
    friend constexpr int g<X>(X);
    friend consteval int f<int>(int);
    friend int h<int>(int);
    friend int i<int>(int);
};
static_assert(f(X()) == 4);
static_assert(g(X()) == 5);
static_assert(f('a') == 4);
int immediate(int k) { return f(k); }
int still_immediate(int k) { return i(k); }
template <class T> class B { friend int j<T>(T); };
static_assert(j(1) == 9);
B<int> of_int;
static_assert(j(1) == 9);
B<X> of_x;
static_assert(j(X()) == 9);
