/* diag-vxx-flags: -Wlambda-escape */
// Cases for -Wlambda-escape (src/frontend/cplusplus/sema/ext/vcc/lambda-escape.cpp): the warning is issued on exactly
// the lines marked "escapes: KIND" and nothing else.
using size = decltype(sizeof 0);
inline void *operator new(size, void *p) noexcept { return p; }
void *global;
template <class F> struct Box { F f; };                // escapes: field
template <class F> struct Ref { F &f; };               // escapes: field
template <class F> struct Outer { F f; };              // escapes: field
template <class F> struct Set { F f; };                // escapes: field
template <class F> void keep(F f) { Box<F> b{f}; b.f(); }
template <class F> void ref(F &f) { Ref<F> r{f}; r.f(); }
template <class F> void outer(F f) { Outer<F> o{f}; o.f(); }
template <class F> void held(F f) { Set<F> s{f}; s.f(0); }
template <class F> void address(const F &f) { global = (void *)&f; }  // escapes: cast
template <class F> void stat(F f) { static F s = f; s(); }            // escapes: static
template <class F> void heap(F f, void *p) { new (p) F(f); }          // escapes: new
template <class F> auto back(F f) { return f; }                       // escapes: return
template <class F> void run(F f) { f(); }
template <class... F> struct Overloaded : F... { using F::operator()...; };
template <class... F> Overloaded(F...) -> Overloaded<F...>;

#include "cxx_lambda_escape_system.h"

void field(int x) { keep([&] { x++; }); }
void reference(int x) { auto l = [&x] { x++; }; ref(l); }
void copied(int x) { auto in = [&] { x++; }; outer([in] { in(); }); }
void derived(int x) { held(Overloaded{[&](int) { x++; }}); }
void pointer(int x) { address([&] { x++; }); }
void statics(int x) { stat([&] { x++; }); }
void placed(int x, void *p) { heap([&] { x++; }, p); }
void returned(int x) { back([&] { x++; })(); }

// allowed: called, passed down, captured by another one that is, visited
void allowed(int x)
{
    run([&] { x++; });
    auto l = [&] { x++; };
    run([&] { l(); });
    l();
    Overloaded o{[&](int) { x = 1; }, [&](char) { x = 2; }};
    o(1);
}
// allowed: captures by value only, so it may go anywhere
void by_value(int x) { keep([x] { (void)x; }); }
// allowed: a system header's algorithm forwards the closure internally
bool through_system_header(int x) { return any_of_like([&] { return x > 0; }); }
