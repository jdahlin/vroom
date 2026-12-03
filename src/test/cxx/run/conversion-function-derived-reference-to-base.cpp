/* [over.ics.ref]/1: a conversion function yielding an lvalue of a class derived
   from T1 binds const T1 & directly, a derived-to-base Conversion (gtest's
   ConvertibleTo<const Instruction &> << to llvm's operator<<(raw_ostream &,
   const Value &)) */
struct os {};
struct value { int v = 3; };
struct user : value {};
struct node { int n; };
struct inst : user, node {};
inline int operator<<(os &, const value &x) { return x.v; }
inline int operator<<(os &, int) { return 9; }
template <class T> struct conv { inst i; operator T() { return i; } };
int main() { os o; conv<const inst &> c; return (o << c) == 3 ? 0 : 1; }
