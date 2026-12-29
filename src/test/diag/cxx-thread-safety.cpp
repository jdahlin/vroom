/* diag-vxx-flags: -Wthread-safety -std=c++23 */
/* diag-mode: -fsyntax-only */
/* [impl.clang] -Wthread-safety: the locks a function holds, by clang's
   attributes; the messages and their places are clang's */
struct [[clang::capability("mutex")]] M { void lock() __attribute__((acquire_capability())); void unlock() __attribute__((release_capability())); bool try_lock() __attribute__((try_acquire_capability(true)));
 void lock_shared() __attribute__((acquire_shared_capability())); void unlock_shared() __attribute__((release_shared_capability())); };
M m; M n; int d __attribute__((guarded_by(m)));
struct __attribute__((scoped_lockable)) G { G(M &x) __attribute__((acquire_capability(x))); G(M&x,int) __attribute__((requires_capability(x))); ~G() __attribute__((release_capability())); };
void a() { m.lock(); }
void b() { m.unlock(); }
void c() { m.lock(); m.lock(); m.unlock(); }
void e(bool k) { if (k) m.lock(); }
void f(bool k) { if (k) m.lock(); d++; if (k) m.unlock(); }
void g() { while (d) { m.lock(); } }
void h() { if (m.try_lock()) { d++; m.unlock(); } d = 2; }
void i() { if (!m.try_lock()) return; d++; m.unlock(); }
void j() { m.lock_shared(); int q = d; d = 1; m.unlock_shared(); }
void k() { G z(m); d++; }
void l() { G z(m, 1); }
void o() { m.lock_shared(); m.unlock(); }
int p() { return d; }
void r(M &x) { x.lock(); }
struct S { M mu; int v __attribute__((guarded_by(mu))); void s() { v = 1; } void t() { G z(mu); v = 1; } void u() __attribute__((requires_capability(mu))) { v++; } void w() { u(); } };
void x(S &s) { s.v = 2; s.mu.lock(); s.v = 2; s.mu.unlock(); s.u(); }
int y(int q) { m.lock(); if (q) return 1; m.unlock(); return 0; }
bool z() { bool ok = m.try_lock(); if (ok) m.unlock(); return ok; }
