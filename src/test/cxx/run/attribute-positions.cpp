// clang's annotate_type before the name of the type, among the
// decl-specifiers (WebKit's CLANG_POINTER_CONVERSION), and several
// __attribute__ after a declarator (SIMDe's vector members).
struct plain {
    int value;
};
template <class T> struct ref {
    T *p;
};

inline [[clang::annotate_type("x")]] plain make() { return {4}; }
template <class T>
inline __attribute__((always_inline))
[[clang::annotate_type("x")]] ref<T> protect(T &r)
{
    return {&r};
}

union lanes {
    __attribute__((aligned(8))) signed char i8
        __attribute__((vector_size(8))) __attribute__((may_alias));
    long whole;
};
int aligned_twice __attribute__((aligned(32))) __attribute__((may_alias)) = 2;

int main()
{
    lanes u;
    u.whole = 0x0102;
    if (sizeof(u.i8) != 8 || u.i8[1] != 1 || alignof(aligned_twice) != 32)
        return 1;
    return make().value + *protect(aligned_twice).p - 6;
}
