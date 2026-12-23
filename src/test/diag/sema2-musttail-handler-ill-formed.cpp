/* diag-vxx-flags: -std=c++20 -fsema2 -fexceptions */
/* sema2: [ext:clang_musttail]: a tail call out of a handler leaves a catch
   block, as out of a try block */
struct D { ~D(); };
int g();
int a() { try { return 0; } catch (...) { [[clang::musttail]] return g(); } }
int b() { try { [[clang::musttail]] return g(); } catch (...) { return 1; } }
int c() { D d; [[clang::musttail]] return g(); }
int d() try { return 0; } catch (...) { [[clang::musttail]] return g(); }
int e() { try { return 0; } catch (...) { D d; { [[clang::musttail]] return g(); } } }
int f(int n) { for (D d; n; n--) [[clang::musttail]] return g(); return 0; }
int h(int n) { if (D d; n) [[clang::musttail]] return g(); return 0; }
template <class T> int t() { try { return 0; } catch (...) { [[clang::musttail]] return g(); } }
int u() { return t<int>(); }
int v() { D d[0]; [[clang::musttail]] return g(); }
