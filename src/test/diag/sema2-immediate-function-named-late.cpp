/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [expr.prim.id]/3: the name of an immediate function in a default argument
   or member initializer is judged where that is used; in a handler of a
   function-try-block, at the handlers' end; in a template, in each
   specialization */
consteval int one() { return 1; }
using Pointer = int (*)();
template <class F> constexpr int call(F f) { return f(); }
int argument(int p = call(one));
int uses_argument() { return argument(); }
struct Member { Pointer p = one; };
Member member;
struct Runs { int p = call(one); Runs() {} };
int handler()
try { throw 1; } catch (...) { Pointer p = &one; return p(); }
template <class T> int in_template(T)
try { return call(one); } catch (...) { Pointer p = &one; return p(); }
int instantiated = in_template(1);
template <class T> int converts(T x) { return call(one) + x; }
int converted = converts(1);
int variable = call(one);
