// [temp.expl.spec], [dcl.fct.def.delete]: a deleted explicit specialization of
// a function template.
template <class T> struct Sub { T *p; };
template <class C> inline int count(Sub<C> s, int n) { return n + 1; }
template <> inline int count(Sub<char> s, int n) = delete;
template <class C> int g(C) { return 1; }
template <> int g<char>(char) = delete;
template <class C> concept callable = requires(C c) { g(c); };
static_assert(callable<int>);
static_assert(!callable<char>);
int main() { Sub<int> s{nullptr}; return count(s, 1) + g(2) - 3; }
