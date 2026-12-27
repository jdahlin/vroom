//% flags -std=c++20
/* [basic.scope.declarative]/4: a function template and a variable or an
   enumerator of the same name in one declarative region refer to different
   entities that are not all functions */
/* diag-differs: clang words it "redefinition of 'a' as different kind of symbol" */
enum E1 { a };
template <class T> void a(T);
int b;
template <class T> void b(T);
