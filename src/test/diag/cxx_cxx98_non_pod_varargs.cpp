/* diag-flags: -std=c++98 */
/* diag-differs: clang names the type and says the call will abort */
// [expr.call] of C++03: a non-POD class object passed through the
// ellipsis has undefined behaviour; clang's -Wnon-pod-varargs is an error
// by default.  A POD one (C++03's definition) is passed.
struct NonPod {
    ~NonPod();
};
struct Pod {
    int a;
};
void f(...);
void g(NonPod np, Pod p)
{
    f(p);
    f(np);
}
