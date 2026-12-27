namespace ns { struct Outer { struct Inner { int f(int); }; enum class E : unsigned { v }; };
int Outer::Inner::f(int x){return x;} }
void f(ns::Outer::Inner) {} void g(ns::Outer::E) {} ns::Outer::Inner value;
// MANGLE: ?value@@3UInner@Outer@ns@@A
// MANGLE: ?f@Inner@Outer@ns@@QEAAHH@Z
// MANGLE: ?f@@YAXUInner@Outer@ns@@@Z
// MANGLE: ?g@@YAXW4E@Outer@ns@@@Z
