/* cxx-run-flags: -w */
/* cxx-run-requires: os!=windows */
/* (a name that is refused there) */
/* [dcl.fct]/5: an array or a function parameter is printed as the pointer it is
   adjusted to; [impl.clang] unnamed types by their place */
#line 1 "names.cpp"
extern "C" int puts(const char *);
#define P puts(__PRETTY_FUNCTION__)
void a(int[3], int *[], const int (*)[2], int(int), int (&)[2], int x[2], int(*)(int[2]), int *(*[3])(int), int *q(char), int *(char, int)) { P; }
void b(int x[3], int z[], const char *const v[2], int w[2][3], void f(int)) { P; }
template <class T> void f(T[4], T(T), T *(*x[2])(T), T g(T)) { P; }
template <class T> consteval const char *name() { return __PRETTY_FUNCTION__; }
struct { int x; } u;
enum { k } en;
union { struct { int y; } z; } w;
namespace n { struct { int m; } v; }
template <auto X> consteval const char *value() { return __PRETTY_FUNCTION__; }
int main()
{
    int r[2];
    a(0, 0, 0, 0, r, 0, 0, 0, 0, 0);
    b(0, 0, 0, 0, 0);
    f<int>(0, 0, 0, 0);
    auto l = [](int) {};
    struct M { int M::*p; };
    puts(name<decltype(u)>());
    puts(name<decltype(en)>());
    puts(name<decltype(w)>());
    puts(name<decltype(w.z)>());
    puts(name<decltype(n::v)>());
    puts(name<decltype(l)>());
    puts(name<decltype([] {}) *>());
    puts(name<int M::*>());
    puts(value<k>());
}
