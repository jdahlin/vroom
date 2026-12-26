/* [impl.clang]: an _Atomic type is no POD of C++03's, so a class with such a member gives its tail
   padding to a class derived from it, or to what follows it as [[no_unique_address]] */
extern "C" int printf(const char *, ...);

struct base { double d; _Atomic(char) c; };
struct derived : base { char e; };
struct array { double d; _Atomic(char) c[1]; };
struct of_array : array { char e; };
struct inner { double d; struct { _Atomic(char) c; } i; };
struct of_inner : inner { char e; };
struct overlapping { [[no_unique_address]] base b; char e; };
struct plain { double d; char c; };
struct of_plain : plain { char e; };

int main()
{
    derived x;
    x.d = 1;
    x.c = 2;
    x.e = 3;
    static_cast<base &>(x).c = 4;
    printf("%d %d %d\n", (int)x.d, (int)x.c, x.e);
    printf("%zu %zu\n", sizeof(derived), __builtin_offsetof(derived, e));
    printf("%zu %zu\n", sizeof(of_array), __builtin_offsetof(of_array, e));
    printf("%zu %zu\n", sizeof(of_inner), __builtin_offsetof(of_inner, e));
    printf("%zu %zu\n", sizeof(overlapping), __builtin_offsetof(overlapping, e));
    printf("%zu %zu\n", sizeof(of_plain), __builtin_offsetof(of_plain, e));
}
