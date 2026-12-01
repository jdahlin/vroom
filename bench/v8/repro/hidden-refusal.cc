template <class... T> struct S { using F = T...[0]; };
auto f();
int x = f();
