/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.unqual]/8: the names in A::operator DV's conversion-type-id are
// looked up in A
extern "C" int printf(const char *, ...);
template <class... T> struct Variant { int n; };
struct A { using DV = Variant<int, char>; operator DV() const; int m = 4; };
A::operator DV() const { return DV{m}; }
struct B { struct In { int n; }; operator In() const; operator In *(); In i{2}; };
B::operator In() const { return i; }
B::operator In *() { return &i; }
int main() { A a; Variant<int, char> v = a; B b; B::In *p = b; B::In q = b; printf("%d %d %d\n", v.n, p->n, q.n); }
