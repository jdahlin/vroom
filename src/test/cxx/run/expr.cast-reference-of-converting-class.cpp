/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [expr.cast]/4: (const T &) of an object of a class with conversion functions: what static_cast can do comes first (a
   temporary of the converted value), else it is the object itself as a T (HarfBuzz's UnsizedArrayOf casts) */
extern "C" int printf (const char *, ...);

template <class T> struct Array
{
  T items[1];
  template <class U> operator U * () { return items; }
  template <class U> operator const U * () const { return items; }
  const T &operator [] (int i) const { return items[i]; }
};
template <class T> struct List : Array<T> {};
struct Glyph { int v; };
struct Other { int v; };

struct Plain { int v; };
struct FromInt { int v; FromInt (int i) : v (i) {} };
struct FromPointer { int v; FromPointer (const Glyph *p) : v (p->v + 400) {} };
struct Held { int v; Held (int, int) : v (0) {} };
struct Converts
{
  int v;
  operator int () const { return v + 100; }
  operator Held () const { Held h (0, 0); h.v = v + 200; return h; }
  explicit operator Plain () const { return Plain {v + 300}; }
};

template <class T> int second (const List<Other> &list)
{
  const Array<T> &glyphs = (const Array<T> &) list;
  return glyphs[0].v + ((const void *) &glyphs == &list);
}

int main ()
{
  const List<Other> list = {{{{5}}}};
  const Array<Glyph> &glyphs = (const Array<Glyph> &) list;
  printf ("%d %d %d\n", glyphs[0].v, (const void *) &glyphs == &list, second<Glyph> (list));
  const Array<Glyph> source = {{{7}}};
  printf ("%d\n", ((const FromPointer &) source).v);
  const Converts c = {2};
  Converts m = {3};
  printf ("%d %d %d\n", (const int &) c, ((const Held &) c).v, ((const Plain &) c).v);
  printf ("%d %d %d\n", (int &&) m, ((Held &&) m).v, ((Other &&) m).v);
  printf ("%d %d\n", ((const Other &) c).v, ((Other &) m).v);
}
