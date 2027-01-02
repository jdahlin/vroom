/* diag-vxx-flags: -Wthread-safety -std=c++23 */
/* diag-mode: -fsyntax-only */
/* [impl.clang] -Wthread-safety: scoped lockable classes, packs, what a
   pointer points to, loops, switches, handlers and conditions that try */
struct [[clang::capability("mutex")]] M { void lock() __attribute__((acquire_capability())); void unlock() __attribute__((release_capability())); bool try_lock() __attribute__((try_acquire_capability(true)));
 void lock_shared() __attribute__((acquire_shared_capability())); void unlock_shared() __attribute__((release_shared_capability())); };
struct A {};
template <class T> struct __attribute__((scoped_lockable)) G { explicit G(T &x) __attribute__((acquire_capability(x))) : m(x) { m.lock(); } G(T &x, A) __attribute__((requires_capability(x))) : m(x) {} ~G() __attribute__((release_capability())) { m.unlock(); } void unlock() __attribute__((release_capability())); void lock() __attribute__((acquire_capability())); T &m; };
template <class... T> void all(T &...x) __attribute__((acquire_capability(x...)));
M m, n;
int d __attribute__((guarded_by(m)));
int *p __attribute__((pt_guarded_by(m)));
void need() __attribute__((requires_capability(m)));
void nots() __attribute__((locks_excluded(m)));
void sure() __attribute__((assert_capability(m)));
void quiet() __attribute__((no_thread_safety_analysis)) { m.lock(); }
void opens(M &x) __attribute__((acquire_capability(x)));
void opens(M &y) { y.lock(); }
void shuts() __attribute__((release_capability(m))) { m.unlock(); }
void bad() __attribute__((acquire_capability(m))) {}
void a() { all(m, n); d = 1; n.unlock(); }
void b() { all(m, n); G g(m, A{}); G<M> h(n, A{}); d = 1; }
void c() { G g(m); g.unlock(); d = 1; g.lock(); d = 2; }
void e() { need(); m.lock(); need(); nots(); m.unlock(); nots(); }
void f() { sure(); d++; }
void g() { *p = 1; p[2] = *p; p = nullptr; m.lock(); *p = 3; m.unlock(); }
void h(int k) { for (int i = 0; i < k; i++) { G q(m); if (i == 3) break; if (i == 4) continue; d++; } d--; }
void i(int k) { switch (k) { case 1: m.lock(); break; case 2: break; } }
void j(int k) { m.lock(); do { d += k; } while (--k && d); m.unlock(); }
void l() { if (m.try_lock() && d) { d = 2; m.unlock(); } }
void o() { opens(m); d = 1; shuts(); }
void q() { m.lock(); try { need(); } catch (...) { m.unlock(); return; } m.unlock(); }
void r() { auto z = [] { d = 1; }; z(); int v = m.try_lock() ? 1 : 0; }
template <class T> void t(T &x) { x.lock(); d = sizeof(T); }
void u() { t(m); }
void w(M *x) { x->lock(); x->unlock(); (*x).lock(); }
bool x() { return d ? true : false; }
void y() { while (true) { G g(m); if (d) return; } }
void z() { m.lock(); { G g(n); goto out; } out: m.unlock(); }
void twice() { G g(m); G h(m); g.unlock(); d = 1; }
void again() { m.lock(); G g(m); }
void inner() { m.lock(); { G g(m); } d = 1; m.unlock(); }
void early() { m.lock(); G g(m); m.unlock(); }
