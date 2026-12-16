/* [ext:clang_atomic] _Atomic of a specialization named here first completes it */
/* cxx-run-flags: -std=c++20 */
template <class T> struct S { T v; };
_Atomic(S<int>) a;
int main() { return sizeof(a) != 4; }
