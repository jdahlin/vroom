/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx2 */
/* cxx-run-flags: -mavx2 */
// Vectors of floats and dwords made vectors of words, alone and two joined: each lane in its place,
// dwords cut off, and a half that is read twice.
extern "C" int printf(const char *, ...);

typedef float Floats __attribute__((vector_size(32)));
typedef unsigned Dwords __attribute__((vector_size(32)));
typedef unsigned short Words __attribute__((vector_size(16)));
typedef short Signed __attribute__((vector_size(16)));
typedef unsigned short AllWords __attribute__((vector_size(32)));
typedef short AllSigned __attribute__((vector_size(32)));

#define JOIN(x, y)                                                             \
    __builtin_shufflevector(x, y, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,    \
                            13, 14, 15)

template <typename To, typename Half, typename From>
__attribute__((noinline)) To joined(From a, From b)
{
    return JOIN(__builtin_convertvector(a, Half),
                __builtin_convertvector(b, Half));
}

/* the halves the other way round: the second is made first */
template <typename To, typename Half, typename From>
__attribute__((noinline)) To swapped(From a, From b)
{
    Half x = __builtin_convertvector(a, Half);
    Half y = __builtin_convertvector(b, Half);
    return JOIN(y, x);
}

__attribute__((noinline)) AllWords twice(Floats a)
{
    Words x = __builtin_convertvector(a, Words);
    return JOIN(x, x);
}

__attribute__((noinline)) AllWords kept(Floats a, Floats b, Words *out)
{
    Words x = __builtin_convertvector(a, Words);
    *out = x;
    return JOIN(x, __builtin_convertvector(b, Words));
}

/* two signednesses are two packs */
__attribute__((noinline)) AllWords mixed(Floats a, Floats b)
{
    return JOIN(__builtin_convertvector(a, Words),
                (Words)__builtin_convertvector(b, Signed));
}

template <typename V> void print(const char *name, V v, int lanes)
{
    printf("%s", name);
    for (int i = 0; i < lanes; i++)
        printf(" %d", v[i]);
    printf("\n");
}

int main()
{
    Floats a = {0.0f, 1.9f, 255.5f, 32767.0f, 32768.0f, 65535.0f, 40000.7f, 3.0f};
    Floats b = {9.0f, 8.5f, 7.0f, 60000.0f, 5.0f, 4.0f, 3.0f, 65535.9f};
    Floats c = {-1.5f, 2.0f, -32768.0f, 32767.0f, 0.5f, -0.5f, 100.0f, -100.0f};
    Floats d = {10.0f, -20.0f, 30.0f, -40.0f, 50.0f, -60.0f, 70.0f, -80.0f};
    Dwords e = {0, 65535, 65536, 0xffffffffU, 0x80000001U, 7, 0x12345678, 1};
    Dwords g = {0x7fff8000, 2, 3, 4, 5, 6, 0xffff0000U, 0x1ffff};
    Words w;

    print("words", joined<AllWords, Words>(a, b), 16);
    print("signed", joined<AllSigned, Signed>(c, d), 16);
    print("dwords", joined<AllWords, Words>(e, g), 16);
    print("swapped", swapped<AllWords, Words>(a, b), 16);
    print("swapped dwords", swapped<AllWords, Words>(e, g), 16);
    print("twice", twice(a), 16);
    print("kept", kept(a, b, &w), 16);
    print("half", w, 8);
    print("mixed", mixed(a, c), 16);
    return 0;
}
