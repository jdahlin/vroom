/* diag-vxx-flags: -ferror-limit=0 -std=c++20 --target=aarch64-linux-gnu */
/* [ext:clang_ptrauth_qualifier]: checked, and then not supported without
   clang's -fptrauth-intrinsics; the type goes on without the qualifier */
#define SIGNED __ptrauth(1, 1, 50)
typedef int *Pointer;
int *SIGNED object;
int *__ptrauth(1) key_alone;
int *const __ptrauth(1) volatile among = 0;
int *__ptrauth(1) __ptrauth(2) twice;
SIGNED Pointer before;
const Pointer SIGNED after = 0;
long SIGNED number;
void (*SIGNED function)();
void parameter(int *SIGNED p);
int *SIGNED result();

int *__ptrauth(1, 1, 1, 1) many;
int *__ptrauth(99, 7) no_key;
int *__ptrauth(0, 7, -1) no_flag;
int *__ptrauth(0, 0, 65536) wide;
int *__ptrauth(1.5) no_integer;
int number_of_keys = 1;
int *__ptrauth(number_of_keys) variable;
int __ptrauth(1) narrow;
struct Class {
    int member;
    int *SIGNED field;
};
int Class::*__ptrauth(1) member;

template <int Key> struct Dependent {
    int *__ptrauth(Key) field;
};
template <class T> struct Holder {
    T __ptrauth(1) value;
    T *__ptrauth(1) get();
};
Holder<int> holder;

template <class T> struct IsSigned {
    static constexpr bool value = false;
};
template <class T> struct IsSigned<T *SIGNED> {
    static constexpr bool value = true;
};
static_assert(IsSigned<int *SIGNED>::value);
static_assert(__is_same(int *SIGNED, int *));

void local(Class *c)
{
    int *SIGNED copy = c->field;
    Pointer SIGNED second = copy;
    auto cast = (int *SIGNED)second;
    auto made = new (int *SIGNED);
    [copy, moved = second] { (void)copy, (void)moved; }();
    copy = cast + *made[0];
    for (int *SIGNED p = copy; p;)
        p = undeclared;
}
