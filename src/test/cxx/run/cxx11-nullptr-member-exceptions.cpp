/* cxx-run-flags: -std=c++14 */
/* [except.handle]/3: std::nullptr_t and a qualification conversion of a
   pointer to member are allowed by the target's specification; an aligned
   typedef-name keeps its alignment past a using-declaration of its class */
struct C {
};
void f() throw(decltype(nullptr)) {}
void (*p)() throw(int *) = f;
void g() throw(int C::*) {}
void (*q)() throw(const int C::*) = g;
namespace N
{
struct T {
    char c;
};
} // namespace N
typedef N::T T __attribute__((aligned(16)));
using N::T;
T x;
int main()
{
    p();
    q();
    return __alignof__(x) == 16 ? 0 : 1;
}
