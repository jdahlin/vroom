/* [class.copy.ctor]/10: a prvalue of a class with a deleted implicit copy
   constructor and no move constructor cannot be copied before C++17 */
/* diag-differs: clang says the deleted constructor is invoked */
/* diag-flags: -std=c++11 */
struct T { int &&r; ~T() {} };
struct S { operator T(); };
void f(S s) { T t = s; }
