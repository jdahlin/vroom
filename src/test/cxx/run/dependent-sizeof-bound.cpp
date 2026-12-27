//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [temp.dep.constexpr]/2: in a function template's own declaration, an array
// bound with sizeof or alignof of a dependent type-id or expression is
// value-dependent; a parameter of that array type is a pointer
// ([dcl.fct]/5), a reference's bound is the instantiation's (V8's
// ReadUnalignedValue(const char p[sizeof(V)])).
extern "C" int printf(const char *, ...);

template <typename V> static V read(const char p[sizeof(V)])
{
    V r;
    __builtin_memcpy(&r, p, sizeof(V));
    return r;
}

template <class T> int pointer_bound(char p[sizeof(T) * 2])
{
    return p[sizeof(T) * 2 - 1];
}

template <class T> int of_parameter(T x, char p[sizeof(x)])
{
    return p[0] + static_cast<int>(sizeof(x));
}

template <class T> int referred(char (&)[sizeof(T)]);
template <class U> int referred(char (&p)[sizeof(U)])
{
    return static_cast<int>(sizeof(p));
}

template <class T> int aligned(char (*)[alignof(T)])
{
    return static_cast<int>(alignof(T));
}

/* a bound the substitution makes negative removes the candidate */
template <class T> int eight(int (&)[sizeof(T) == 8 ? 1 : -1]) { return 8; }
template <class T> int eight(...) { return 0; }

template <class T> auto sized(T) -> char (&)[sizeof(T)];

int main()
{
    char b[16] = {5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7};
    char e[8] = {1};
    int one[1] = {0};
    printf("%ld %d %d\n", read<long>(b), pointer_bound<long>(b),
           of_parameter(1L, e));
    printf("%d %d\n", referred<long>(e), aligned<int>(nullptr));
    printf("%d %d\n", eight<long>(one), eight<char>(one));
    printf("%d\n", static_cast<int>(sizeof(sized(1L))));
}
