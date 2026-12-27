/* [namespace.udecl]/19, [class.access.base]/5: the access of an enumerator a
   class has is that of the binding lookup selected: the last using-declaration
   of it in the class ([impl.clang]), the first base's when two bases introduce
   it, whichever of the paths to it is accessible */
enum E { a, b };
class Mixed {
  using enum E;

public:
  using E::a;
};
class Reverse {
protected:
  using enum E;

public:
  using E::b;
};
struct Open {
  using enum E;
};
class Closed {
  using enum E;
};
struct First : Open, Closed {};
struct Another {
  using enum E;
};
struct ThroughOther : private Open, Another {};
struct Public : Open {
  using Open::a;
};
int main()
{
  static_assert(Mixed::a == a);
  static_assert(Reverse::b == b);
  static_assert(First::a == a);
  static_assert(Public::a == a);
  static_assert(ThroughOther::a == a);
  return 0;
}
