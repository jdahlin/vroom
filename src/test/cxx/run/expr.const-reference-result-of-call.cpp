struct fltSemantics {
  int a;
  constexpr fltSemantics(int x) : a(x) {}
};
struct APFloat {
  static const fltSemantics semIEEEdouble;
  static constexpr const fltSemantics &IEEEdouble() { return semIEEEdouble; }
};
struct T {
  static const fltSemantics &Sem;
};
const fltSemantics &T::Sem = APFloat::IEEEdouble();
const fltSemantics APFloat::semIEEEdouble(5);
int main() { return T::Sem.a == 5 ? 0 : 1; }
