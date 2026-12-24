/* cxx-run-flags: -fsema2 */
/* [support.srcloc.cons]/2: a source_location in an inherited constructor's
   default member initializers names the constructor of the base */
namespace std { struct source_location { struct __impl { const char *_M_file_name, *_M_function_name; unsigned _M_line, _M_column; };
 const __impl *p; static consteval source_location current(const __impl *p = __builtin_source_location()) noexcept { source_location l; l.p = p; return l; }
 constexpr const char *function_name() const { return p->_M_function_name; } }; }
using SL = std::source_location; extern "C" int puts(const char *);
struct Z { constexpr Z(const char *s = "") { puts(SL::current().function_name()); } };
struct P { SL l = SL::current(); P() {} P(int) {} template <class T> P(T, char) {} };
struct B : P { using P::P; SL m = SL::current(); };
template <class T> struct Q { Q(T) {} };
template <class T> struct R : Q<T> { using Q<T>::Q; SL m = SL::current(); };
namespace n { struct V : B { using B::B; SL m = SL::current(); }; }
int main() { puts(B(1).m.function_name()); puts(B(1, 'c').m.function_name()); puts(R<int>(1).m.function_name()); puts(n::V(1).m.function_name()); puts(n::V(1).l.function_name()); }
