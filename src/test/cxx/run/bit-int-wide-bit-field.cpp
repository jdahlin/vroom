//% requires arch=x86_64
//% flags -std=c++23
/* [class.bit] with [ext:clang_bit_int]: bit-fields of more than 128 bits,
   beside others in their bytes; the values and bytes are clang's */
using U = unsigned _BitInt(200);
using B = _BitInt(300);
struct S { U a : 150; _BitInt(200) b : 130; int c : 3; };
struct T { int p : 5; B b : 190; unsigned _BitInt(129) z : 129; unsigned q : 7; };
struct L { unsigned _BitInt(1000) a : 700; unsigned _BitInt(1000) b : 9; };
constexpr S k{((U)1 << 149) | 7, -9, -2};
static_assert(k.a == (((U)1 << 149) | 7) && k.b == -9 && k.c == -2);
#ifdef _WIN32
/* (Microsoft's: one of another size begins its own unit) */
static_assert(sizeof(S) == 72 && sizeof(T) == 80);
constexpr int last_of_a = 0x20, in_b = 33, at_c = 64;
#else
static_assert(sizeof(S) == 40 && sizeof(T) == 48);
constexpr int last_of_a = 0x60, in_b = 34, at_c = 35;
#endif
constexpr bool changed()
{
    S s{};
    s.a = ~(U)0;
    s.b = 4;
    s.b -= 5;
    s.a++;
    return s.a == 0 && s.b == -1 && s.c == 0;
}
static_assert(changed());
int main()
{
    S s{};
    s.a = ((U)1 << 149) + 5;
    s.b = -3;
    s.c = 1;
    if (s.a != ((U)1 << 149) + 5 || s.b != -3 || s.c != 1)
        return 1;
    auto *bytes = (unsigned char *)&s;
    if (bytes[0] != 5 || bytes[18] != last_of_a || bytes[in_b] != 0xff || (bytes[at_c] & 7) != 1)
        return 2;
    T t{};
    t.p = -7;
    t.b = (B)-5 << 180;
    t.z = ~(unsigned _BitInt(129))2;
    t.q = 99;
    t.b += 1;
    t.z--;
    if (t.p != -7 || t.b != ((B)-5 << 180) + 1 || t.q != 99 ||
        t.z != ~(unsigned _BitInt(129))3)
        return 3;
    S copy = k;
    volatile S v = {k.a, k.b, k.c};
    if (copy.a != k.a || v.a != k.a || v.b != k.b || copy.b != -9)
        return 4;
    L l{};
    l.a = ~(unsigned _BitInt(1000))0;
    l.b = 257;
    if (l.a != ((unsigned _BitInt(1000))1 << 700) - 1 || l.b != 257)
        return 5;
    l.a = 0;
    if (l.a != 0 || l.b != 257)
        return 6;
    return changed() ? 0 : 7;
}
