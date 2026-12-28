/* diag-vxx-flags: -ferror-limit=0 --target=x86_64-pc-windows-msvc -std=c++20 */
/* [ext:microsoft_calling_convention] a pointer of 4 bytes is named, sized and declared; an expression with one in its
   type is refused, unevaluated ones too */
using U = unsigned long long;
using P = int *__ptr32;
int x;
extern int *wide;
extern P given;
P *of_given = &given;

/* made of something */
P of_object = (P)&x;
P of_string = (P) "ab";
P in_array[2] = {(P)&x, 0};
P implicit = &x;
P by_name = reinterpret_cast<P>(wide);
bool tested = (P)0x100000000ull;
constexpr U number = (U)(P)0x100000000ull;
bool sum = (P)0 + 0x40000000 == nullptr;
U extended = (U)((P)0 + 0x20000000);
int bound = sizeof(int[(P)0x100000000ull ? 1 : 2]);
struct Member {
    P p = (P)5ull;
} member;

/* used */
int read(U q)
{
    return *(P)q;
}
bool equal(U a, U b)
{
    return (P)a == (P)b;
}
long long difference(U a, U b)
{
    return (P)a - (P)b;
}
int *widened_again(P p)
{
    return p;
}
void atomic(P *r)
{
    __atomic_fetch_add(r, 1, 5);
    __atomic_add_fetch(r, 1, 5);
}

/* what it points to has the width in its type */
__typeof__(*given) pointee = 3;
template <class T> struct Pointee;
template <class T> struct Pointee<T *> {
    typedef T type;
};
Pointee<P>::type element = 3;
auto *of_element = &element;

/* unevaluated */
int chosen(int &);
char chosen(...);
template <class T> int same(T *, T *);
char same(...);
extern bool flag;
int by_reference = sizeof(chosen(*given));
int by_deduction = sizeof(same(given, wide));
int by_operator = sizeof(given == wide);
int by_condition = sizeof(flag ? given : wide);
template <class From, class To>
concept ByStatic = requires(From from) { static_cast<To>(from); };
template <class From, class To>
concept ByReinterpret = requires(From from) { reinterpret_cast<To>(from); };
template <class From, class To>
concept ByConst = requires(From from) { const_cast<To>(from); };
bool static_to = ByStatic<int *, P>;
bool static_from = ByStatic<P, int *>;
bool reinterpret_to = ByReinterpret<int *, P>;
bool reinterpret_from = ByReinterpret<P, int *>;
bool const_to = ByConst<int *, P>;
bool to_wide = __is_convertible(P, int *);
bool to_narrow = __is_constructible(P, int *);
struct Class {
    void member();
};
struct Arrow {
    Class *__ptr32 operator->();
};
template <class T>
concept HasMember = requires(T object) { object->member(); };
bool has_member = HasMember<Arrow>;
using Element = Pointee<P>::type;
void take(Element &);
template <class T>
concept Taken = requires(T &object) { take(object); };
bool taken = Taken<int>;
bool bound_to_wide = __is_constructible(int &, Element &);
bool bound_to_narrow = __is_convertible(int &, const Element &);

/* a template's */
template <class T> struct Holds {
    T *__ptr32 p;
};
int of_function = sizeof(Holds<int()>);
template <class T> using Narrow = T *__ptr32;
int of_alias = sizeof(Narrow<void()>);
template <class T> bool instantiated()
{
    return (T)0x100000000ull;
}
bool called = instantiated<P>();

/* (these are not) */
P null = 0;
static_assert(sizeof(P) == 4 && sizeof(P[3]) == 12);
static_assert(sizeof(Holds<int>) == 4 && sizeof(Narrow<const int>) == 4);
template <class T> struct Matched {
    static constexpr bool value = false;
};
template <class T> struct Matched<T *> {
    static constexpr bool value = true;
};
static_assert(Matched<P>::value);
inline void *widened(const void *__ptr32 p)
{
    return (void *)(U)(unsigned long)p;
}
inline void *__ptr32 narrowed(const void *p)
{
    return ((void *__ptr32)(unsigned long)(U)p);
}
