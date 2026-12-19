/* [basic.scope.hiding]/2: a class or enumeration name is hidden by a variable,
   function or enumerator of the same declarative region, "in any order", also
   when a using-declaration or using-enum-declaration brought that name
   ([enum.udecl]/2, [namespace.udecl]/12) */
enum class E { a = 5, c = 6 };
namespace N {
enum F { d = 7 };
int h;
} // namespace N

using enum E;
struct a {
  int v;
};
enum c : int { c1 };
using N::d;
struct d {
  int v;
};
using N::h;
struct h {
  int v;
};

struct S {
  using enum E;
  enum a : int { b };
  enum a made = b;
};

int main()
{
  static_assert(a == E::a);
  static_assert(c == E::c);
  static_assert(d == N::d);
  struct a x = {1};
  struct d y = {2};
  struct h z = {3};
  enum c made = c1;
  static_assert(S::a == E::a);
  S s;
  return x.v + y.v + z.v == 6 && s.made == S::b && made == c1 ? 0 : 1;
}
