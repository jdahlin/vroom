/* diag-vxx-flags: -Wthread-safety -std=c++23 */
/* diag-mode: -fsyntax-only */
/* [impl.clang] -Wthread-safety: locks named in templates and their nested
   classes, by a member function's parameters, and functions that are the lock
   themselves (Scudo's and google-benchmark's); the messages are clang's */
#define T(x) __attribute__((x))
class T(capability("mutex")) M {
  public:
    void lock() T(acquire_capability()) { inner.lock2(); }
    void unlock() T(release_capability());
    bool tryLock() T(try_acquire_capability(true));
    void assertHeld() T(assert_capability(this)) {}
    void slow() T(acquire_capability());
    struct T(capability("mutex")) I { void lock2() T(acquire_capability()); } inner;
};
class T(scoped_lockable) SL {
  public:
    explicit SL(M &m) T(acquire_capability(m)) : m(m) { m.lock(); }
    ~SL() T(release_capability()) { m.unlock(); }
  private:
    M &m;
};
template <class C> struct A {
    struct Un { M mu; int v T(guarded_by(mu)) = 0; };
    struct R : Un { char pad[64]; };
    struct alignas(64) P { M mu; int v T(guarded_by(mu)) = 0; };
    R *get(int) { return rs; }
    P *getp(int) { return ps; }
    int plain(int i) { R *r = get(i); SL l(r->mu); return r->v; }
    int plainp(int i) { P *r = getp(i); SL l(r->mu); return r->v; }
    int asserted(int i) { R *r = get(i); r->mu.assertHeld(); return r->v; }
    int need(R *r) T(requires_capability(r->mu));
    int needp(P *r) T(requires_capability(r->mu)) { return r->v; }
    int outer(R *r) { SL l(r->mu); return need(r); }
    int nested(R *r) { int t = 0; for (int i = 0; i < 3; i++) { { SL l(r->mu); t += r->v; } { SL l(r->mu); t += r->v; } } return t; }
    R rs[4]; P ps[4];
};
template <class C> int A<C>::need(R *Region) { return Region->v; }
struct D { M mu; int v T(guarded_by(mu)); int f() { SL l(mu); return v; } int g() T(requires_capability(mu)); int h(); };
int D::g() { return v; }
int D::h() { return v; }
struct E : D { int k() { SL l(mu); return v; } int n() { return v; } };
int all(A<int> &a, E &e) { return a.plain(1) + a.plainp(1) + a.asserted(1) + a.outer(a.rs) + a.nested(a.rs) + e.k() + e.n(); }
int q(A<int> &a) { return a.need(a.rs) + a.needp(a.ps); }

/* attributes before a function and after its declarator are one list
   (libc++'s std::lock) */
template <class X> [[clang::no_thread_safety_analysis]] void unchecked(X &m) T(acquire_capability(m)) { m.slow(); m.slow(); }
void twice(M &m) { unchecked(m); unchecked(m); m.unlock(); }

/* [temp.pre]/8, note 4: a friend defined in a class template is templated;
   its loop over a dependent range is for the instantiation (V8's Torque) */
template <class X> struct Held {
    M mu; int v T(guarded_by(mu)); X all[3];
    friend int sum(Held &h) { int s = 0; for (auto &x : h.all) s += x; return s + h.v; }
    friend int locked(Held &h) { SL l(h.mu); int s = h.v; for (auto &x : h.all) s += [&] { int n = 0; for (auto &y : h.all) n += y; return n; }() + x; return s; }
};
int friends(Held<int> &h) { return sum(h) + locked(h); }
