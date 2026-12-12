void a(int*) {}
void b(const int*) {}
void d(int&) {}
void e(const int&) {}
void f(int&&) {}
void g(int*, int*) {}

// MSVC: ?a@@YAXPEAH@Z
// MSVC: ?b@@YAXPEBH@Z
// MSVC: ?d@@YAXAEAH@Z
// MSVC: ?e@@YAXAEBH@Z
// MSVC: ?f@@YAX$$QEAH@Z
// MSVC: ?g@@YAXPEAH0@Z
void repeated(bool, bool, int*, int*) {}
// MSVC: ?repeated@@YAX_N0PEAH1@Z
