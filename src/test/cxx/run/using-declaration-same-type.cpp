/* a using-declaration naming a typedef-name, class or enumeration of the
   same type as a declaration of the name in the scope is no conflict; the
   class then answers an elaborated-type-specifier */
namespace X { typedef unsigned size_type; struct S { int v; }; }
typedef unsigned size_type;
using X::size_type;
namespace E {
  typedef X::S S;
  using X::S;
  struct S s;
}
int main()
{
  size_type n = 3;
  E::s.v = 4;
  if (n + E::s.v != 7)
    return 1;
  return 0;
}
