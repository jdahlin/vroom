/* What the headers of MSVC, the Windows SDK and clang's <intrin.h> are written with; the suite looks for the
   names below, which are cl's. */

/* a pointer of 4 bytes, <basetsd.h>'s POINTER_32: laid out and named; code that reads one is refused */
struct Request {
    short length;
    void *__ptr32 data;
    char last;
    const char *__ptr32 names[2];
};
static_assert(sizeof(Request) == 20 && __builtin_offsetof(Request, last) == 8);
static_assert(sizeof(void *__ptr32) == 4 && alignof(void *__ptr32) == 4);
static_assert(sizeof(void *__ptr64) == 8 && sizeof(void *) == 8);
inline void *widened(const void *__ptr32 p)
{
    return reinterpret_cast<void *>(static_cast<unsigned long long>(
        reinterpret_cast<unsigned long>(p)));
}
template <class T> struct Named {
    static int f()
    {
        return 1;
    }
};
int *__ptr32 narrow; /* ?narrow@@3PAHA */
int names()
{
    return Named<const void *__ptr32>::f() + /* ?f@?$Named@PBX@@SAHXZ */
           Named<int *const __ptr32>::f() +  /* ?f@?$Named@QAH@@SAHXZ */
           Named<char *__ptr32 *>::f();      /* ?f@?$Named@PEAPAD@@SAHXZ */
}

/* [[msvc::constexpr]], of <vcruntime_new.h>'s placement operator new */
[[nodiscard]] [[msvc::constexpr]] inline int two()
{
    return 2;
}
int called()
{
    return two();
}

/* static after a declaration that is not: internal, for the earlier uses too */
extern "C" void fill(int *);
int before()
{
    int value;
    fill(&value);
    return value;
}
extern "C" {
static __inline void fill(int *value)
{
    *value = 3;
}
}
