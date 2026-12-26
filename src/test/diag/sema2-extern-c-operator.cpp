/* diag-vxx-flags: -std=c++20 */
/* [dcl.link]/6: an operator function with C language linkage is one function */
struct A {
};
struct B {
};
extern "C" bool operator==(A, A);
extern "C" bool operator==(B, B);
bool operator<(A, A);
extern "C" bool operator<(A, A);
