/* [dcl.attr.grammar], [impl.clang]: gsl::Owner and gsl::Pointer, with a type or none, are hints. */
struct [[gsl::Owner]] owner { int value = 1; };
struct [[gsl::Pointer(int)]] pointer { int value = 2; };
template<class T> struct [[nodiscard, gsl::Owner]] box final { T value; };
int main() { return owner().value + pointer().value + box<int>{-3}.value; }
