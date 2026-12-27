/* [expr.static.cast]/2, [class.temporary]: static_cast of a prvalue to a reference of its class */
extern "C" int printf(const char*,...);
struct Un { int *p; Un(int *p = nullptr) : p(p) {} };
template <class T> struct B : Un { B() = default; };
template <class T> struct P { int *b; B<T> binding() const { return static_cast<B<T> &&>(Un(b ? b : nullptr)); } };
int main() { int i = 5; P<int> p{&i}; printf("%d\n", *p.binding().p); }
