/* More is inlined of a function that is written `inline` than of one that is not: a member function defined in its
 * class, a constexpr one and an instance of a template are as any other, as clang's inlinehint has it.
 *
 * Why: all of those had the limit of `inline`.  V8's evacuator had the bodies of thirty descriptors, templates that
 * loop over an object's slots, three times over: mark-compact.cc was 1.54 times clang's instructions, ten files 1.36,
 * and are 1.35 and 1.27.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: of_template: (?:callq|jmp)\t_Z4workIiEvPT_S1_
 * MATCH: of_class: (?:callq|jmp)\t_ZN1S4workEPiS0_
 * NO-MATCH: of_written: (?:callq|jmp)\t_ZN1S7writtenEPiS0_
 * NO-MATCH: of_written_template: (?:callq|jmp)\t_Z7writtenIiEvPT_S1_
 * NO-MATCH: of_declared: (?:callq|jmp)\t_ZN1S8declaredEPiS0_
 */
void take(int *, int *, int);
#define BODY                                                                   \
    for (; a < b; a++) {                                                       \
        take(a, b, *a);                                                        \
        if (*a & 1)                                                            \
            take(b, a, 3);                                                     \
        if (*b > 7)                                                            \
            take(a, a, *b + 5);                                                \
        if (*a != 9)                                                           \
            take(b, b, *a - 4);                                                \
        b[1] = a[2] ^ b[3];                                                    \
        a[4] += b[5] * 3;                                                      \
        b[6] -= a[7] | 64;                                                     \
    }
template <class T> void work(T *a, T *b)
{
    BODY
}
template <class T> inline void written(T *a, T *b)
{
    BODY
}
struct S {
    static void work(int *a, int *b)
    {
        BODY
    }
    static inline void written(int *a, int *b)
    {
        BODY
    }
    static inline void declared(int *a, int *b);
};
void S::declared(int *a, int *b)
{
    BODY
}
extern "C" {
void of_template(int *a, int *b) { work(a, b); }
void of_class(int *a, int *b) { S::work(a, b); }
void of_written(int *a, int *b) { S::written(a, b); }
void of_written_template(int *a, int *b) { written(a, b); }
void of_declared(int *a, int *b) { S::declared(a, b); }
}
