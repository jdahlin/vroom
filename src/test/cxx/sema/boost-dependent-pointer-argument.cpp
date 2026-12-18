// Boost boost/intrusive/detail/function_detector.hpp: TestStatic<&U::f> with a
// parameter of pointer-to-function type, U a template parameter of the
// function: its value is known at the call, not refused.
// EXPECT: pass
typedef char NotFoundType; struct StaticFunctionType { char c[2]; }; struct NonStaticFunctionType { char c[3]; };
template <class T, class NonStaticType, class NonStaticConstType, class StaticType>
class Detect {
  template <NonStaticType> struct TestNonStaticNonConst;
  template <NonStaticConstType> struct TestNonStaticConst;
  template <StaticType> struct TestStatic;
  template <class U> static NonStaticFunctionType Test(TestNonStaticNonConst<&U::f> *, int);
  template <class U> static NonStaticFunctionType Test(TestNonStaticConst<&U::f> *, int);
  template <class U> static StaticFunctionType Test(TestStatic<&U::f> *, int);
  template <class U> static NotFoundType Test(...);
public:
  static const int check = int(sizeof(Test<T>(0, 0)) - sizeof(NotFoundType));
};
struct V { int *f(int &); };
static_assert(Detect<V, int *(V::*)(int &), int *(V::*)(int &) const, int *(*)(int &)>::check == 2, "nonstatic");
int main() {}
