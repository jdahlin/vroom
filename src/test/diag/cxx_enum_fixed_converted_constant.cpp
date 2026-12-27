//% flags -std=c++20
/* [dcl.enum]/5, [expr.const]/10: with a fixed underlying type an enumerator's
   initializer is a converted constant expression of it: no narrowing
   conversion, no floating-integral conversion, no explicit conversion
   function, a conversion function chosen by overload resolution, and the
   value a constant */
/* diag-differs: clang words these "constant expression evaluates to 300 which cannot be narrowed to type 'char'" and the like */
struct Both {
  constexpr operator int() const { return 1; }
  constexpr operator long() const { return 2; }
};
struct Tie {
  constexpr operator int() const { return 1; }
  constexpr operator char() const { return 2; }
};
struct Explicit {
  explicit constexpr operator int() const { return 1; }
};
int not_constant = 3;
enum Narrowed : char { a = 300 };
enum Negative : unsigned { b = -1 };
enum Floating : int { c = 1.0 };
enum Ambiguous : short { d = Both{} };
enum Unordered : int { e = Tie{} };
enum NoExplicit : int { f = Explicit{} };
enum Variable : int { g = not_constant };
enum Huge : int { h = 5000000000 };
