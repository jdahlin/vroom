/* [over.literal]/1, [expr.prim.id.qual]: a literal operator called by its qualified name */
namespace A { inline namespace L { namespace S { int operator""_ba(const char *s, unsigned long n) { return n; } } } using namespace L; }
int f(const char *s, unsigned long n) noexcept { return A::S::operator""_ba(s, n) + A::L::S::operator "" _ba(s, n); }
int main() { using A::S::operator""_ba; return f("ab", 2) - 4 + operator""_ba("a", 0) + "a"_ba - 1; }
