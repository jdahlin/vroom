/* [namespace.udecl]/19 with [class.access.base]/6: a public using-declaration
   of a private base's member template makes the member public, and a call
   through a class derived from the using class converts the object to the
   class that has the using-declaration (googletest's FlatTuple::Get) */
struct Base {
  template <class T> int get(T t) { return t + 1; }
};
struct Mid : private Base {
  using Base::get;
};
struct Top : Mid {};

int main() {
  Top t;
  int r = t.get(6);
  if (r != 7)
    return 1;
  return 0;
}
