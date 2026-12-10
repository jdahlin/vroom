/* [dcl.fct.default]: a default argument added after a using-declaration
   named the function is analysed (a bad one is an error); calls relying
   on it are not judged */
/* diag-differs: clang words it "cannot initialize a parameter of type 'int' with an lvalue of type 'const char[2]'" */
namespace A { void f(int); }
using A::f;
namespace A { void f(int = "x"); }
