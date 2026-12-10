/* [temp.explicit]/3: before C++11 [impl.clang] instantiates a template of
   another namespace by its unqualified name */
/* cxx-run-flags: -std=c++98 */
namespace N { template<class T> struct X { T f() { return 3; } }; template<class T> int g(T t) { return t; } }
using namespace N;
template struct X<int>;
template int g(int);
int main() { X<int> x; return x.f() + g(1) - 4; }
