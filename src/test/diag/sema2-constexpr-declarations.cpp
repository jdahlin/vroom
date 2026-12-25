/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]: declarations that disagree, and functions and variables
   whose error is reported once */
struct Q { Q() = default; Q(const Q &) = default; Q(int); ~Q(); };
struct T { T(); };
struct W { T t; };
struct Friends {
    friend Q::Q() noexcept;
    friend Q::Q(const Q &) noexcept;
    friend Q::Q(int);
    friend constexpr W::W();
};
void local() { extern constexpr int i; }
constexpr int nothing() { return undeclared; }
constexpr int k1 = nothing();
constexpr int empty() { return; }
constexpr int k2 = empty();
constexpr int called() { return undeclared(); }
constexpr int k3 = called();
constexpr int *unconvertible = 42 - 42;
static_assert(unconvertible == 0);
void outer(char c) { struct X { static constexpr char f() { return c; } }; }
void variable(int k)
{
    int arr[k];
    constexpr int n = 1 +
        sizeof(arr) * 3;
}
struct M { constexpr int zero() const { return 0; } };
constexpr int id(int a) { return a; }
void cases(int n) { switch (n) { case M().zero: case id(0): return; } }
struct S { int *p; };
S *const sp = nullptr;
struct Folded { int c : (S *)(long)(sp) == (S *)(long)(sp); };
