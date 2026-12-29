#pragma once
typedef unsigned long word;
typedef __builtin_va_list list_of_arguments;
enum { Limit = 12 };
struct Shared { int a; word b; };
inline int measure(const Shared &s) { return s.a + Limit; }
template <class T> struct Box { T value; T get() const { return value; } };
namespace lib {
struct Inner { int n; };
inline int depth(Inner i) { return i.n; }
static int counter = 1;
extern "C" int c_function(int);
}
#define ROW(n) inline int row_##n() { return n; }
ROW(1) ROW(2)
#undef ROW
