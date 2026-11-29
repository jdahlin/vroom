/* [temp.mem.func]/1, [dcl.decl]/4: members of a class template (a member
   class template too) defined outside the class repeat the declaration's
   trailing requires-clause; [over.load]/2, [temp.over.link]: members that
   differ only in it take the definition with their own. */
struct Outer {
  template <int K> struct Inner;
};
template <int K>
struct Outer::Inner {
  int scaled(int x, int by = 2) const requires(K > 0);
  int f() const requires(K > 0);
  int f() const requires(K <= 0);
  int v = 3;
};
template <int K>
int Outer::Inner<K>::scaled(int x, int by) const
  requires(K > 0)
{
  return x * by + v;
}
template <int K> int Outer::Inner<K>::f() const requires(K > 0) { return 1; }
template <int K> int Outer::Inner<K>::f() const requires(K <= 0) { return 2; }

int main() {
  Outer::Inner<1> a;
  Outer::Inner<0> b;
  if (a.f() != 1 || b.f() != 2)
    return 1;
  if (a.v != 3 || b.v != 3)
    return 2;
  if (a.scaled(5) != 13)
    return 3;
  return 0;
}
