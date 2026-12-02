/* [over.over]/2, [temp.arg.explicit]/3: &C::call<&C::a> among three member
   templates call whose non-type parameters are member pointers of different
   signatures names the one the argument fits (V8's
   V8Console::call<&V8Console::memoryGetterCallback> in v8-console.cc) */
struct Info { int v; };
struct Args { int w; };
using Fn = int (*)(const Info &);
struct C {
  int a(const Info &i) { return i.v + 1; }
  int b(const Info &i, int k) { return i.v + k; }
  int c(const Args &x, int k) { return x.w * k; }
  template <int (C::*f)(const Info &)> static int call(const Info &i) { C o; return (o.*f)(i); }
  template <int (C::*f)(const Info &, int)> static int call(const Info &i) { C o; return (o.*f)(i, 10); }
  template <int (C::*f)(const Args &, int)> static int call(const Info &i) { C o; return (o.*f)(Args{i.v}, 3); }
};
int take(Fn f, int v) { return f(Info{v}); }
int main() {
  if (take(&C::call<&C::a>, 1) != 2) return 1;
  if (take(&C::call<&C::b>, 1) != 11) return 2;
  if (take(&C::call<&C::c>, 2) != 6) return 3;
  return 0;
}
