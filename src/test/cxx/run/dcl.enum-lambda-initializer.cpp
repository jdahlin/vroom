/* [dcl.enum]/2: an enumerator initialized by the call of a lambda */
//% flags -std=c++20
enum class M { kN, kL = [] { return 1; }(), kLast };
int c = (int)M::kLast;
int main() { return c - 2; }
