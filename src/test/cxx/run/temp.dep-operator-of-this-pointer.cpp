/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [temp.dep]/2: `this` in a template is type-dependent: an operator of it and of another class's object is chosen in
   each specialization (HarfBuzz's this+offset) */
extern "C" int printf (const char *, ...);
template <class B> struct Size;
template <class B> struct Size<const B *> { static constexpr int of = sizeof (B); };

template <int N> struct Offset {
  template <class B> friend int operator + (const B &, const Offset &) { return Size<B>::of; }
  template <class B> friend int operator - (const Offset &, const B &) { return Size<B>::of; }
  template <class B> friend int operator ->* (const Offset &, const B &) { return Size<B>::of; }
  template <class B> friend int operator , (const Offset &, const B &) { return Size<B>::of; }
  template <class B> friend int operator && (const Offset &, const B &) { return Size<B>::of; }
  template <class B> friend int operator == (const Offset &, const B &) { return Size<B>::of; }
  template <class B> friend int operator += (Offset &, const B &) { return Size<B>::of; }
  template <class B> int operator [] (const B &) const { return Size<B>::of; }
  template <class B> int operator = (const B &) { return Size<B>::of; }
};

template <class A> struct Table {
  mutable Offset<1> to;
  A more;
  void print () const
  {
    const Table *table = this;
    printf ("%d %d %d %d %d\n", this + to, to - this, to ->* this, (to, this), to && this);
    printf ("%d %d %d %d %d\n", to == this, to += this, to[this], to = this, table + table->to);
  }
};

int main ()
{
  Table<int> ints = {};
  Table<char[100]> chars = {};
  ints.print ();
  chars.print ();
}
