/* the value of a const record of one member, read without a load: each kind of member, and what is no such record */
int printf(const char *, ...);
typedef union { unsigned long long bits; double other; } Union;
typedef struct { float f; } Float;
typedef struct { double d; } Double;
typedef struct { signed char c; } Char;
typedef struct { _Bool b; } Bool;
typedef struct { int *p; } Pointer;
typedef struct { union { struct { short s; } in; } u; } Deep;
typedef struct { int bit : 5; } Bit;
typedef union { char small; long long large; } Partly;
typedef struct { int a[1]; } Array;
int target = 42;
static const Union u = {.bits = 0xfedcba9876543210}, d = {.other = 2.5}, zero = {0};
static const Float f = {1.5f};
static const Double g = {-3.25};
static const Char c = {-7};
static const Bool b = {5};
static const Pointer p = {&target};
static const Deep deep = {{{-300}}};
static const Bit bit = {-3};
static const Partly partly = {.small = 9};
static const Array array = {{77}};
const Char extern_char = {'x'};
#define COPY(T, x) ({ T *volatile at = &(T){0}; *at = x; *at; })
int main(void)
{
    printf("%llx %g %llx\n", COPY(Union, u).bits, COPY(Union, d).other, COPY(Union, zero).bits);
    printf("%g %g %d %d\n", COPY(Float, f).f, COPY(Double, g).d, COPY(Char, c).c, COPY(Bool, b).b);
    printf("%d %d %d\n", *COPY(Pointer, p).p, COPY(Deep, deep).u.in.s, COPY(Bit, bit).bit);
    printf("%d %d %c\n", COPY(Partly, partly).small, COPY(Array, array).a[0], COPY(Char, extern_char).c);
    printf("%d %d\n", u.bits == 0xfedcba9876543210, *p.p == 42 && p.p == &target);
}
