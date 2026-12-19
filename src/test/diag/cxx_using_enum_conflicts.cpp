//% flags -std=c++20
/* [enum.udecl]/2, [namespace.udecl]/12, [basic.scope.declarative]/4: the
   enumerators conflict with a function, a function template or an enumerator
   of the name in the scope */
/* diag-differs: clang words it "target of using declaration conflicts with declaration already in scope" */
enum class E { a, b, c };
enum class F { a };
void b();
template <class T> void c(T);
using enum E;
using enum F;
