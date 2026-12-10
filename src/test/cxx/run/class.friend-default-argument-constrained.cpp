// a constrained friend definition keeps its default argument; a default
// argument that completes a specialization with friend defaults of its own
/* cxx-run-flags: -std=c++20 */
/* cxx-run-symbols-differ: vcc mangles a constrained friend without its
   befriending class (TODO.md) */
template <class T>
struct A {
    friend int f(A, int n = 7)
        requires true
    {
        return n;
    }
};

template <class T>
struct B {
    static int g() { return 20; }
    friend int h(B, int n = 1) { return n; }
};

struct C {
    friend int i(C, int n = B<int>::g()) { return n; }
    friend int k0(C, int n = 0) { return n; }
    friend int k1(C, int n = 1) { return n; }
    friend int k2(C, int n = 2) { return n; }
    friend int k3(C, int n = 3) { return n; }
    friend int k4(C, int n = 4) { return n; }
    friend int k5(C, int n = 5) { return n; }
    friend int k6(C, int n = 6) { return n; }
    friend int k7(C, int n = 7) { return n; }
    friend int k8(C, int n = 8) { return n; }
    friend int k9(C, int n = 9) { return n; }
    friend int k10(C, int n = 10) { return n; }
    friend int k11(C, int n = 11) { return n; }
};

int main()
{
    if (f(A<int>{}) != 7 || i(C()) != 20 || h(B<int>()) != 1 || k11(C()) != 11)
        return 1;
    return 0;
}
