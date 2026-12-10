/* [dcl.init]/17.6.3 before C++17: a const result of a conversion function
   binds to no move constructor */
/* diag-differs: clang says the deleted copy constructor is invoked */
/* diag-flags: -std=c++11 */
struct T { T(); T(T &&); };
struct S { operator const T(); };
void f(S s) { T t = s; }
