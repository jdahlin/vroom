/* [ext:clang_c11_keywords] _Static_assert, _Alignas, _Alignof and _Noreturn in
   C++: other spellings of static_assert, alignas, alignof and the noreturn
   attribute (clang: -Wc11-extensions) */
typedef unsigned long uint64_t;
typedef struct chunk {
    _Alignas(16) uint64_t h;
    int n;
} chunk;
_Static_assert(sizeof(chunk) == 16, "chunk is 16 bytes");
_Static_assert(_Alignof(chunk) == 16);
struct wide {
    _Static_assert(sizeof(int) == 4, "member scope");
    _Alignas(int) char c;
    _Alignas(32) char d;
};
template <class T> struct sized {
    _Static_assert(sizeof(T) == 4, "template member scope");
    static const int value = sizeof(T);
};
namespace ns {
_Static_assert(_Alignof(long) == sizeof(long), "namespace scope");
}
extern "C" _Noreturn void exit(int);
struct leaver {
    _Noreturn static void leave(int code) { exit(code); }
};
static _Noreturn void leave(int code)
{
    leaver::leave(code);
}
static int left(int code)
{
    leave(code); /* (no return is asked for) */
}
int main()
{
    _Static_assert(sizeof(char) == 1, "block scope");
    left(_Alignof(wide) + sized<int>::value + sizeof(wide) + _Alignof(char) -
           32 - 4 - 64 - 1);
}
