// [temp.arg.nontype]/2: a pointer to member parameter's argument is a
// converted constant expression: the name of a constexpr variable that holds
// &C::m, as LLVM's SandboxIR names an overload of a member function chosen
// by a variable's type.
struct P {
  int a = 3;
  int f(int x) const { return x + a; }
  int f(int x, int y) const { return x + y + a; }
  void set(int v) { a = v; }
  void set(int v, int w) { a = v + w; }
};

template <int (P::*F)(int) const> struct Call {
  static int run(const P &p, int x) { return (p.*F)(x); }
};

template <int P::*M, void (P::*S)(int)> struct Setter {
  static int run(P &p, int v)
  {
    (p.*S)(v);
    return p.*M;
  }
};

int main()
{
  constexpr int (P::*Pick)(int) const = &P::f;
  constexpr void (P::*Store)(int) = &P::set;
  constexpr int P::*Data = &P::a;
  P p;
  if (Call<Pick>::run(p, 4) != 7)
    return 1;
  if (Setter<Data, Store>::run(p, 10) != 10)
    return 2;
  if (Call<&P::f>::run(p, 1) != 11)
    return 3;
  return 0;
}
