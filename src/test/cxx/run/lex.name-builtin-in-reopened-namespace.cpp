//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* A name spelled __builtin_ is the implementation's ([lex.name]/3): a
   namespace reopened in an extern "C++" block does not hide the builtin
   that A's function template g calls when it is instantiated (libc++'s
   __math::fabs after glibc's <math.h>). */
namespace A {
template <class T>
double g(T x)
{
    return __builtin_fabs(x);
}
}
extern "C++" {
namespace A {
typedef _Float16 half_t;
}
}
namespace A {
double z = g(-1.5);
}
int main()
{
    if (A::z != 1.5)
        return 1;
    if (sizeof(A::half_t) != 2)
        return 2;
    return 0;
}
