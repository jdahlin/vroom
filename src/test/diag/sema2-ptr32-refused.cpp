/* diag-vxx-flags: --target=x86_64-pc-windows-msvc -std=c++20 */
/* [ext:microsoft_calling_convention] a pointer of 4 bytes: what is made of its value is refused, in constants too */
using U = unsigned long long;
using P = int *__ptr32;
constexpr U number = (U)(P)0x100000000ull;
int bound = sizeof(int[(P)0x100000000ull ? 1 : 2]);

template <class T> struct Holds {
    T *__ptr32 p;
};
int of_function = sizeof(Holds<int()>);
template <class T> using Narrow = T *__ptr32;
int of_alias = sizeof(Narrow<void()>);

bool to_wide = __is_convertible(P, int *);
bool to_narrow = __is_convertible(int *, P);
int chosen(int *);
char chosen(...);
extern P given;
int which = sizeof(chosen(given));

/* (what is only declared, of null or in a template's pattern is not) */
P null = 0;
static_assert(sizeof(Holds<int>) == 4 && sizeof(Narrow<const int>) == 4);
template <class T> struct Pointee {
    static constexpr bool matched = false;
};
template <class T> struct Pointee<T *> {
    static constexpr bool matched = true;
};
static_assert(Pointee<P>::matched);
inline void *widened(const void *__ptr32 p)
{
    return (void *)(U)(unsigned long)p;
}
