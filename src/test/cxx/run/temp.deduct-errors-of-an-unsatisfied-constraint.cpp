/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.constr.constr]: errors inside a constraint that is not satisfied are its answer, not the enclosing
// question's: neither the trait nor the implicit copy fails for them (WebKit's LengthPercentage)
extern "C" int printf(const char *, ...);
template <class A, class B> concept Derives = __is_base_of(B, A);
template <auto R, class U> struct Raw {};
template <class T> concept Numeric = Derives<T, Raw<T::range, typename T::Unit>>;
struct Ref { int v; template <class T> requires Numeric<T> Ref(T) : v(1) {} Ref(int i) : v(i) {} };
struct Data { Ref r; Data(Ref r) : r(r) {} Data(const Data &) = default; };
static_assert(__is_constructible(Data, Data &));
int main() { Data a(Ref(3)); Data b(a); printf("%d\n", b.r.v); }
