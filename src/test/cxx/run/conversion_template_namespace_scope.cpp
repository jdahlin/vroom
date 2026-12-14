// a conversion function template returning an aggregate, copy-initializing a
// namespace-scope object: the result is the object's initializer ([class.temporary]/4)
struct A { int v; };
struct B { template<class T> operator T() { return T{3}; } };
A a = B();
const A &r = B();
int main() { return (a.v == 3 ? 0 : 1) + (r.v == 3 ? 0 : 2); }
