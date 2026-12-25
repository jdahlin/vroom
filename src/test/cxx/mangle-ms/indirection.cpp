void a(int*) {}
void b(const int*) {}
void d(int&) {}
void e(const int&) {}
void f(int&&) {}
void g(int*, int*) {}

// MANGLE: ?a@@YAXPEAH@Z
// MANGLE: ?b@@YAXPEBH@Z
// MANGLE: ?d@@YAXAEAH@Z
// MANGLE: ?e@@YAXAEBH@Z
// MANGLE: ?f@@YAX$$QEAH@Z
// MANGLE: ?g@@YAXPEAH0@Z
void repeated(bool, bool, int*, int*) {}
// MANGLE: ?repeated@@YAX_N0PEAH1@Z
