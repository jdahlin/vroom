//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* [expr.const]/3, [class.static.data]/4: a static const member whose
   initializer names an enumerator of an extern "C" block that also opens
   a namespace std (libc++ after glibc's headers), and the members whose
   initializers read it, are constants. */
extern "C" {
namespace std {
inline namespace __1 {
namespace __math {
}
}
}
enum { E = 4 };
_Float16 z;
}
namespace std {
inline namespace __1 {
struct S {
    static const unsigned short a = E;
    static const int b = a;
    static const int c = a | 1;
};
}
}
static_assert(std::S::b == 4 && std::S::c == 5);
int main()
{
    if (std::S::c != 5)
        return 1;
    return 0;
}
