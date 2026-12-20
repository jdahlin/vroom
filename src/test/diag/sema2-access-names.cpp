/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access]: a member's name is checked wherever it is used: a type
   alias, an enumerator a using-enum-declaration brings in, a nested
   enumeration in a nested-name-specifier, an unscoped enumeration's
   enumerator; within the class, and of a public member, it may be */
enum class E { v };
class A {
    using T = int;
    using enum E;
    enum class N { w };
    enum { u };

  public:
    using P = long;
    int inside() { return T(1) + static_cast<int>(N::w) + u; }
};
int a1() { A::T x = 1; return x; }
int a2() { return static_cast<int>(A::v); }
int a3() { return static_cast<int>(A::N::w); }
int a4() { return A::u; }
long a5() { A::P y = 2; return y; }
