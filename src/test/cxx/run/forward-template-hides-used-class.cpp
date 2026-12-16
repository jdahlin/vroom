/* a class template declared, not yet defined, hides an enclosing or
   using-directive class of its name (harfbuzz AAT::Lookup) */
namespace OT { struct Lookup {}; }
namespace AAT {
using namespace OT;
template <typename T> struct Lookup;
template <typename T> struct F { friend struct Lookup<T>; int v; };
template <typename T> struct Lookup { int get(F<T> &f) { return f.v; } };
}
int main() { AAT::F<int> f = {0}; AAT::Lookup<int> l; return l.get(f); }
