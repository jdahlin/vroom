/* [dcl.enum]/5, [expr.const]/10: with a fixed underlying type an initializer
   of class type is implicitly converted to that type: the conversion function
   overload resolution chooses for it, whatever other conversion functions
   there are ([over.match.conv]) */
struct Both {
  constexpr operator int() const { return 1; }
  constexpr operator long() const { return 2; }
};
struct Narrow {
  constexpr operator long() const { return 3; }
  explicit constexpr operator int() const { return 99; }
};
struct Small {
  constexpr operator char() const { return 4; }
  constexpr operator long() const { return 5; }
};
enum ExactInt : int { a = Both{} };
enum ExactLong : long { b = Both{} };
enum class FromLong : short { c = Narrow{} };
enum FromChar : int { d = Small{} };
int main()
{
  static_assert(a == 1 && b == 2);
  static_assert(static_cast<int>(FromLong::c) == 3);
  static_assert(d == 4);
  return 0;
}
