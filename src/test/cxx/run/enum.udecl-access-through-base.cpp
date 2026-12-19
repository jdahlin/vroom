/* [class.access.base]/5, [namespace.udecl]/19: names a using-enum-declaration
   gave a class are accessible where the base-specifiers and the access of
   the declaration say */
enum E { a, b };
struct S {
protected:
  using enum E;
};
struct D : S {
  static bool in_member() { return a == 0 && b == 1; }
};
struct Open {
  using enum E;
};
struct Protected : protected Open {
  static bool in_member() { return a == 0; }
};
struct Deeper : Protected {
  static bool in_member() { return b == 1; }
};
struct Friendly {
private:
  using enum E;
  friend int main();
};
int main()
{
  Open o;
  Friendly f;
  if (!D::in_member() || !Protected::in_member() || !Deeper::in_member())
    return 1;
  return Friendly::a == 0 && o.b == 1 && f.b == 1 ? 0 : 2;
}
