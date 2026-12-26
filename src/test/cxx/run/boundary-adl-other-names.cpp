// [temp.point]/7: what the main file declares that no call in the header's
// own specializations looks for changes none of them: another name in the
// same namespace, the same names in another namespace, and the definition
// of a template the header only declared
#include "boundary-adl-other-names.h"
namespace n
{
int g(S s) { return s.v; }
} // namespace n
namespace m
{
struct T {
    int v;
};
int f(T t) { return t.v; }
bool operator==(T a, T b) { return a.v == b.v; }
} // namespace m
template <class T> int later(T t) { return g(t); }
int main() { return use() != 8 || f(m::T{2}) != 2 || !(m::T{1} == m::T{1}); }
