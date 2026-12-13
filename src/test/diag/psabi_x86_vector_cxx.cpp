/* diag-mode: -c */
/* diag-flags: --target=x86_64-linux-gnu -std=c++17 */
/* -Wpsabi in C++: an out-of-line member at its definition, and the call of a
   named function (a virtual call is reported too, at the start of its object
   expression where clang's is the member name: not in this test).  The definitions of
   templates, inline functions and constructors the C lowering found are
   lost with it (TODO.md "C++ direct builder: -Wpsabi on calls"); git history
   has the full test. */
typedef int v8 __attribute__((vector_size(32)));

struct S {
    v8 member(v8 a);
    static v8 in_class(v8);
    virtual v8 over(v8);
};
v8 S::member(v8 a) { return a; }

/* nothing: internal linkage, through a pointer */
namespace
{
v8 internal(v8 a) { return a; }
} // namespace
void silent(v8 *p, v8 (*f)(v8)) { *p = internal(*p); *p = f(*p); }

/* a call of a function only declared */
v8 declared(v8);
v8 caller(v8 *p) { return declared(*p); }
