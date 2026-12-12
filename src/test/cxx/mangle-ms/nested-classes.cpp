namespace ns { struct Outer { struct Inner { int f(int); }; enum class E : unsigned { v }; };
int Outer::Inner::f(int x){return x;} }
void f(ns::Outer::Inner) {} void g(ns::Outer::E) {} ns::Outer::Inner value;
// MSVC: ?value@@3UInner@Outer@ns@@A
// MSVC: ?f@Inner@Outer@ns@@QEAAHH@Z
// MSVC: ?f@@YAXUInner@Outer@ns@@@Z
// MSVC: ?g@@YAXW4E@Outer@ns@@@Z
