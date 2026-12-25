/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.names]/7: a constrained alias's check, kept for the
   instantiation that visits the member or statement */
template <class T>
    requires(sizeof(T) == 1)
using A = T;
template <class T> struct Member {
    A<T> x;
};
Member<int> member;
template <class T> int body() { return sizeof(A<T>); }
int called = body<int>();
template <class T> struct Function {
    void f() { A<T> y{}; }
};
void use(Function<int> w) { w.f(); }
