/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [expr.const]: a class whose default member initializer calls a consteval
   function without a value has an immediate default constructor, and so has
   each class with such a subobject: the use of the outermost is the error */
consteval int allocate();
struct Base { int b = allocate(); };
struct D : Base {};
struct M { Base m; };
template <class T> struct TB { int b = allocate(); };
void f1() { D d; }
void f2() { M m; }
void f3() { Base *p = new Base(); }
void f4() { Base b = Base(); }
void f5() { M m = M(); }
void f6() { TB<int> t; }
struct TD : TB<char> {};
void f7() { TD t; }
struct W { M m; W() {} };
struct W2 { M m; W2() : m() {} };
template <class T> struct V { M m; constexpr V() {} };
V<int> v;
struct Q : Base { Q() = default; };
void f8() { Q q; }
void f9() { Base a[2]; }

/* in a constexpr constructor template's: that is immediate, and its use is
   the error (and clang's, the aggregate's in the mem-initializer) */
template <class> struct List : Base { constexpr List() : Base{} {} };
List<void> list{};
template <class> struct Parentheses : Base { constexpr Parentheses() : Base() {} };
Parentheses<void> parentheses{};
template <class> struct None : Base { constexpr None() {} };
None<void> none{};

/* one with a value is none */
consteval int three() { return 3; }
struct Three { int b = three(); };
struct Holds { Three t; };
void has_value() { Holds h; }
