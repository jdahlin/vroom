// [expr.type.conv]/1: a name that also names a type in an enclosing scope
// (e.g. a parameter shadowing a type) is a primary-expression when not
// followed by '(' or '{'.

namespace ns {
struct tag {};
} // namespace ns

using namespace ns;

int take(int x, int tag) { return x + tag; }

int main() { return take(10, 32) == 42 ? 0 : 1; }
