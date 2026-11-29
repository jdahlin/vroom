/* diag-mode: -c */
/* diag-flags: --target=x86_64-linux-gnu -std=c++20 */
/* [temp.expl.spec]: an explicit specialization declares no name its
   declaration only uses (A, u32): one the analysis refuses (a pointer to
   member as a template-parameter) leaves them known, so the error after it
   is the one reported. */
struct A {
    int d;
};
typedef unsigned u32;
template <int A::*, class T> bool copy(T *) { return true; }
template <> bool copy<&A::d, u32>(u32 *);
A a;
void g() { u32 v = sizeof(a); break; }
