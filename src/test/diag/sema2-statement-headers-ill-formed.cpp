/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* each part of a statement's header (init-statement, the condition or its
   declaration, increment, range) is met by what walks statements: whether a
   noexcept's statement expression throws ([except.spec]), the enclosing
   function's variables a local class uses ([class.local]/1), and the packs a
   lambda-expression's body names ([temp.variadic]/5) */
void use(int);
struct It { int *p; int &operator*() const noexcept; It &operator++() noexcept; bool operator!=(It) const noexcept; };
struct ItT { int *p; int &operator*() const noexcept; ItT &operator++(); bool operator!=(ItT) const noexcept; };
struct R { It begin() const noexcept; It end() const noexcept; };
struct RT { It begin() const; It end() const noexcept; };
struct RI { ItT begin() const noexcept; ItT end() const noexcept; };
struct RD { It begin() const noexcept; It end() const noexcept; ~RD() noexcept(false); };
R good() noexcept; R bad(); RT bt() noexcept; RI ri() noexcept; RD rd() noexcept;
struct El { El(int); El(int, int) noexcept; ~El(); };
int thr(); int nt() noexcept; constexpr int one() { return 1; }
extern int arr[3];
void f() {
#define A(n, v, ...) static_assert(noexcept(({ __VA_ARGS__; 1; })) == v, #n);
A(1, true, for (int x : good()) nt();)
A(2, false, for (int x : bad()) nt();)
A(3, false, for (int x : bt()) nt();)
A(4, false, for (int x : ri()) nt();)
A(5, false, for (El x : good()) nt();)
A(6, false, for (int x : good()) thr();)
A(7, true, for (int x : arr) nt();)
A(8, false, for (int x : rd()) nt();)
A(9, false, for (int k = thr(); int x : arr) nt();)
A(10, false, if (int k = thr(); k) nt();)
A(11, false, while (int k = thr()) nt();)
A(12, false, for (int i = 0; i < thr(); i++) nt();)
A(13, false, for (int i = 0; i < 3; i += thr()) nt();)
A(14, false, switch (int k = thr(); k) { default: nt(); })
A(15, false, do nt(); while (thr());)
A(17, true, try { thr(); } catch (...) { nt(); })
A(18, false, try { thr(); } catch (int) { nt(); })
A(19, false, try { nt(); } catch (...) { thr(); })
A(20, false, if constexpr (true) thr();)
A(21, true, if constexpr (false) thr(); else nt();)
}
void enclosing(int p, int q, int r) {
    struct L {
        void a() { for (int i = p; i < q; i += r) use(i); }
        void b() { for (int k = p; int x : {q, r}) use(x); }
        void c() { if (int k = p; k < q) use(r); }
        void d() { while (int k = p) use(q); }
        void e() { switch (int k = p; q) { case 1: use(r); } }
        void g() { do use(p); while (q); }
        void h() { try { use(p); } catch (...) { use(q); } }
        void i() { asm("" : : "r"(p)); }
    };
}
template <class... T> int each(T... t)
{
    ([&] { for (T i = t; i < t; i += t) use(i); }(), ...);
    ([&] { if (T k = t; k) use(1); }(), ...);
    ([&] { switch (int k = 1; k) { case sizeof(T): use(1); } }(), ...);
    ([&] { while (T k = t) break; }(), ...);
    ([&] { int a[] = {1}; for (int x : a) use(sizeof(T)); }(), ...);
    return 0;
}
int expanded = each(0, 0L);
