/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.arg.nontype]: the name of a function template as an argument of a template not known yet
template<class C> constexpr bool isW(C c) { return c == ' '; }
struct Str { const char *p; template<bool isF(char)> bool only() const { return isF(p[0]); } };
template<class T> bool g(T& t) { return t.template only<isW>(); }
template<class T> bool h(T& t) { return t.template only<&isW>(); }
template<class T> bool k(T& t) { return t.template only<isW<char>>(); }
int main() { Str s{" "}; return !(g(s) && h(s) && k(s)); }
