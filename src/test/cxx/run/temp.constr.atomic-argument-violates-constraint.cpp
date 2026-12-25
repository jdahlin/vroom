/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.constr.atomic]/3: a concept's argument that does not substitute (UC<SR> violates UC's own constraint) leaves
// the constraint not satisfied
template<class T, class U> concept same = __is_same(T, U);
template<class T> concept NR = requires { typename T::Q; };
template<NR R> struct UC;
template<class T> concept Calc = same<T, UC<typename T::Raw>>;
template<NR R> struct UC { using Raw = R; };
struct SR { int v; }; struct S { using Raw = SR; };
struct NQ { using Q = int; };
template<Calc T> bool r(const T&) { return true; }
template<class T> bool r(const T&) { static_assert(!Calc<T>); return false; }
int main() { auto g = [](auto a) -> bool { return r(a); }; return g(S{}) + !g(UC<NQ>{}) + g(NQ{}); }
