/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording (clang: "reference to non-static member function must be called") */
struct C {
  C &m();
  const C &m() const;
  C &g() { return m; }
  void h() { C &(C::*p)() = &C::m; (void)p; }
};
