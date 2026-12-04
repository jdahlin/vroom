// [temp.deduct.call]/6, [conv.mem]/2: &While::children, an overload set, is
// no argument for a parameter of Stmt::* (While::* does not convert to it),
// and deduces T = While for children_t T::* from the one member whose
// type matches (clang's Stmt.cpp check_implementations).
struct good { int v = 1; };
struct bad { int v = 0; };
struct Stmt { int children() { return 1; } int children() const { return 2; } };
struct While : Stmt { int children() { return 3; } int children() const { return 4; } };
typedef int children_t();
template <class T> good implements(children_t T::*) { return good(); }
static bad implements(children_t Stmt::*) { return bad(); }
int main() { return implements(&While::children).v == 1 ? 0 : 1; }
