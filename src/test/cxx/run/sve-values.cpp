// arm64's sizeless SVE types by value: arguments and results in z and p
// registers, those past the registers by address, across calls that do not
// keep them, through pointers to functions, at every vector length the
// processor has.  A processor without SVE has nothing to run, nor has macOS,
// whose 64-bit lanes are long long and which has no getauxval() or prctl().
#if defined __aarch64__ && defined __linux__
extern "C" int printf(const char *, ...);
extern "C" unsigned long getauxval(unsigned long);
extern "C" int prctl(int, ...);

#define SVE __attribute__((target("sve")))
#define NOINLINE __attribute__((noinline))
typedef __SVBool_t Predicate;
typedef __SVUint32_t Words;
typedef __SVUint64_t Doublewords;
typedef __SVFloat64_t Doubles;

static int failed;
#define CHECK(e) ((e) ? (void)0 : (void)(failed++, printf("line %d: %s\n", __LINE__, #e)))

static unsigned words[64];
static unsigned long doublewords[32];
static double doubles[32];

SVE static Predicate all() { return __builtin_sve_svptrue_pat_b32(31); }
SVE static unsigned long lanes(Predicate p)
{
    return __builtin_sve_svcntp_b32(all(), p);
}
SVE static unsigned long equal(Words w, unsigned to)
{
    return lanes(__builtin_sve_svcmpeq_n_u32(all(), w, to));
}
SVE static Words load(const unsigned *from)
{
    return __builtin_sve_svld1_u32(all(), from);
}
SVE static Words filled(unsigned with)
{
    unsigned all_of[64];
    for (unsigned &one : all_of)
        one = with;
    return load(all_of);
}

// (an ordinary function, which may change z8-z31 above their low halves, and
// every p register)
NOINLINE static int clobber(int x)
{
    asm volatile(".arch_extension sve\n\tdup z0.b, #85\n\tfmov d8, d8\n\tfmov d15, d15\n\t"
                 "dup z16.b, #85\n\tdup z23.b, #85\n\t"
                 "pfalse p0.b\n\tpfalse p3.b\n\tpfalse p4.b\n\tpfalse p15.b"
                 :
                 :
                 : "v0", "v16", "v23", "p0", "p3", "p4", "p15");
    return x + 1;
}

SVE NOINLINE static Words second(Words, Words b) { return b; }
SVE NOINLINE static Predicate third(Predicate, Predicate, Predicate c, Predicate)
{
    return c;
}
SVE NOINLINE static Words kept(Words a, int n, Predicate p, int *seen)
{
    *seen = clobber(n);
    CHECK(lanes(p) == 2);
    return a;
}
// ten vectors and six predicates: two and two are on the caller's stack
SVE NOINLINE static unsigned long many(Words a, Words b, Words c, Words d,
                                       Words e, Words f, Words g, Words h,
                                       int x, Words i, Words j, Predicate p,
                                       Predicate q, Predicate r, Predicate s,
                                       Predicate t, Predicate u, double y)
{
    unsigned long n = lanes(all());
    CHECK(equal(a, 1) == n && equal(b, 2) == n && equal(c, 3) == n);
    CHECK(equal(d, 4) == n && equal(e, 5) == n && equal(f, 6) == n);
    CHECK(equal(g, 7) == n && equal(h, 8) == n && equal(i, 9) == n);
    CHECK(equal(j, 10) == n && x == 42 && y == 1.5);
    CHECK(lanes(p) == 0 && lanes(q) == 1 && lanes(r) == 2 && lanes(s) == 3);
    CHECK(lanes(t) == 4 && lanes(u) == 1);
    i = a; // (the copy is the callee's)
    return equal(i, 1);
}
SVE NOINLINE static Words changed(Words a, const unsigned *from)
{
    a = load(from);
    return a;
}
// a scalar floating-point argument takes a z register's number
SVE NOINLINE static Words mixed(double x, Words a, float y, Words b)
{
    if (x == 2.0 && y == 3.0f)
        return b;
    return a;
}
template <typename T> struct Of {
    SVE static Predicate first(unsigned long n);
};
template <> SVE Predicate Of<unsigned>::first(unsigned long n)
{
    return __builtin_sve_svwhilelt_b32_u64(0, n);
}
struct Base {
    SVE virtual Words get(Words a, Words b) { return a; }
};
struct Derived : Base {
    SVE Words get(Words a, Words b) override { return b; }
};
// what a caller has in z8-z23 and p4-p15 is there after a call of a function
// of SVE values
SVE NOINLINE static void preserved()
{
    unsigned long left = 0;
    int seen = 0;
    int *at = &seen;
    Words (*f)(Words, int, Predicate, int *) = kept;
    unsigned long n;
    asm volatile("mov z8.s, #8\n\tmov z15.s, #15\n\tmov z16.s, #16\n\t"
                 "mov z23.s, #23\n\tptrue p4.s, vl1\n\tptrue p15.s, vl2\n\t"
                 "ptrue p0.s, vl2\n\tmov z0.s, #3\n\t"
                 "mov w0, #5\n\tmov x1, %2\n\tblr %1\n\t"
                 "ptrue p0.b\n\t"
                 "cmpeq p1.s, p0/z, z8.s, #8\n\tcntp x2, p0, p1.s\n\t"
                 "cmpeq p1.s, p0/z, z15.s, #15\n\tcntp x3, p0, p1.s\n\t"
                 "add x2, x2, x3\n\t"
                 "mov z1.s, #16\n\tcmpeq p1.s, p0/z, z16.s, z1.s\n\t"
                 "cntp x3, p0, p1.s\n\tadd x2, x2, x3\n\t"
                 "mov z1.s, #23\n\tcmpeq p1.s, p0/z, z23.s, z1.s\n\t"
                 "cntp x3, p0, p1.s\n\tadd x2, x2, x3\n\t"
                 "cmpeq p1.s, p0/z, z0.s, #3\n\t"
                 "cntp x3, p0, p1.s\n\tadd x2, x2, x3\n\t"
                 "cntp x3, p0, p4.s\n\tadd x2, x2, x3\n\t"
                 "cntp x3, p0, p15.s\n\tadd %0, x2, x3"
                 : "=r"(left)
                 : "r"(f), "r"(at)
                 : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9",
                   "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17",
                   "x30", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8",
                   "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22",
                   "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30",
                   "v31", "p0", "p1", "p2", "p3", "p4", "p15", "memory", "cc");
    n = __builtin_sve_svcntw_pat(31);
    CHECK(left == 5 * n + 3 && seen == 6);
}

SVE NOINLINE static void values(int how)
{
    const unsigned long n = __builtin_sve_svcntw_pat(31);
    Predicate two = Of<unsigned>::first(2);
    int seen = 0;
    CHECK(equal(second(filled(1), filled(2)), 2) == n);
    CHECK(lanes(third(all(), all(), two, all())) == 2);
    CHECK(equal(kept(filled(7), 4, two, &seen), 7) == n && seen == 5);
    Words a = filled(1), copy = a;
    CHECK(many(a, filled(2), filled(3), filled(4), filled(5), filled(6),
               filled(7), filled(8), 42, filled(9), filled(10),
               Of<unsigned>::first(0), Of<unsigned>::first(1), two,
               Of<unsigned>::first(3), Of<unsigned>::first(4),
               Of<unsigned>::first(1), 1.5) == n);
    CHECK(equal(changed(a, words), 3) == 1);
    CHECK(equal(a, 1) == n && equal(copy, 1) == n);
    CHECK(equal(mixed(2.0, a, 3.0f, filled(6)), 6) == n);
    Derived derived;
    Base *base = &derived;
    CHECK(equal(base->get(a, filled(5)), 5) == n);
    Words (*volatile through)(Words, Words) = second;
    CHECK(equal(through(a, filled(4)), 4) == n);
    // assignment, a conditional, a pointer, a reference, zero
    Words x = how ? a : filled(9);
    CHECK(equal(x, how ? 1 : 9) == n);
    Words *to = &x;
    *to = filled(11);
    const Words &r = x;
    CHECK(equal(r, 11) == n);
    x = copy = filled(12);
    CHECK(equal(x, 12) == n && equal(copy, 12) == n);
    Predicate none{};
    CHECK(lanes(none) == 0 && lanes(Predicate()) == 0);
    auto closure = [](Words w) SVE { return w; };
    CHECK(equal(closure(x), 12) == n);
}

SVE NOINLINE static void builtins(unsigned long bytes)
{
    CHECK(__builtin_sve_svcntb_pat(31) == bytes);
    CHECK(__builtin_sve_svcntw_pat(31) == bytes / 4);
    CHECK(__builtin_sve_svcntd_pat(31) == bytes / 8);
    CHECK(__builtin_sve_svcntb_pat(3) == 3);
    CHECK(__builtin_sve_svcntb_pat(20) == 0);
    CHECK(__builtin_sve_svcntp_b64(__builtin_sve_svptrue_pat_b64(31),
                                   __builtin_sve_svptrue_pat_b64(2)) == 2);
    Predicate every = __builtin_sve_svptrue_pat_b64(31);
    CHECK(__builtin_sve_svcntp_b64(
              every, __builtin_sve_svwhilelt_b64_u64(5, 6)) == 1);
    CHECK(__builtin_sve_svcntp_b64(
              every, __builtin_sve_svwhilelt_b64_u64(6, 5)) == 0);
    CHECK(__builtin_sve_svcntp_b32(
              all(), __builtin_sve_svwhilelt_b32_u64(~0ul - 1, ~0ul)) == 1);
    Predicate found = __builtin_sve_svcmpeq_n_u32(all(), load(words), 3);
    CHECK(__builtin_sve_svptest_any(all(), found));
    CHECK(__builtin_sve_svcntp_b32(
              all(), __builtin_sve_svbrkb_b_z(all(), found)) == 3);
    CHECK(!__builtin_sve_svptest_any(
        all(), __builtin_sve_svcmpeq_n_u32(all(), load(words), 1000)));
    // (inactive lanes are not found)
    CHECK(!__builtin_sve_svptest_any(
        all(),
        __builtin_sve_svcmpeq_n_u32(Of<unsigned>::first(3), load(words), 3)));
    Doublewords wide = __builtin_sve_svld1_u64(every, doublewords);
    found = __builtin_sve_svcmpeq_n_u64(every, wide, (1ul << 40) + 1);
    CHECK(__builtin_sve_svcntp_b64(
              every, __builtin_sve_svbrkb_b_z(every, found)) == 1);
    Doubles real = __builtin_sve_svld1_f64(every, doubles);
    found = __builtin_sve_svcmpeq_n_f64(every, real, 0.5);
    CHECK(__builtin_sve_svcntp_b64(
              every, __builtin_sve_svbrkb_b_z(every, found)) == 1);
    // the first element, of the governing predicate's
    CHECK(__builtin_sve_svptest_first(all(), Of<unsigned>::first(1)));
    CHECK(!__builtin_sve_svptest_first(all(), found));
    // -0.0 equals 0.0
    CHECK(__builtin_sve_svptest_any(
        every, __builtin_sve_svcmpeq_n_f64(every, real, -0.0)));
}

// V8's Uint8Array.prototype.toHex: bytes, lookups in a table and a pair of
// vectors stored element by element in turn
SVE NOINLINE static void hexadecimal(const unsigned char *from,
                                     unsigned char *to, unsigned long length)
{
    const auto every = __builtin_sve_svptrue_pat_b8(31);
    const auto table = __builtin_sve_svdupq_n_u8(
        '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd',
        'e', 'f');
    for (unsigned long i = 0;; i += __builtin_sve_svcntb_pat(31)) {
        const auto some = __builtin_sve_svwhilelt_b8_u64(i, length);
        if (!__builtin_sve_svptest_first(every, some))
            break;
        const auto input = __builtin_sve_svld1_u8(some, from + i);
        auto high = __builtin_sve_svlsr_n_u8_x(every, input, 4);
        auto low = __builtin_sve_svand_n_u8_x(every, input, 0x0f);
        high = __builtin_sve_svtbl_u8(table, high);
        low = __builtin_sve_svtbl_u8(table, low);
        __clang_svuint8x2_t both = __builtin_sve_svcreate2_u8(low, low);
        both = __builtin_sve_svcreate2_u8(high, low);
        const auto copy = both;
        __builtin_sve_svst2_u8(some, to + i * 2, copy);
    }
}

NOINLINE static void digits()
{
    unsigned char from[300], to[601];
    for (int i = 0; i < 300; i++)
        from[i] = static_cast<unsigned char>(i * 7);
    static const int lengths[] = {0, 1, 15, 16, 17, 255, 299};
    for (int length : lengths) {
        for (unsigned char &c : to)
            c = '!';
        hexadecimal(from, to, static_cast<unsigned long>(length));
        bool right = true;
        for (int i = 0; i < length; i++)
            right = right && to[2 * i] == "0123456789abcdef"[from[i] >> 4] &&
                    to[2 * i + 1] == "0123456789abcdef"[from[i] & 15];
        for (int i = 2 * length; i < 601; i++)
            right = right && to[i] == '!';
        CHECK(right);
    }
}

int main()
{
    if (!(getauxval(16) >> 22 & 1)) // AT_HWCAP, HWCAP_SVE
        return 0;
    for (unsigned i = 0; i < 64; i++)
        words[i] = i;
    for (unsigned i = 0; i < 32; i++) {
        doublewords[i] = (1ul << 40) + i;
        doubles[i] = i * 0.5;
    }
    for (int bytes = 16; bytes <= 256; bytes += 16) {
        // PR_SVE_SET_VL gives the longest one there is up to `bytes`
        int have = prctl(50, bytes);
        if (have < 0 || (have & 0xffff) != bytes)
            continue;
        builtins(static_cast<unsigned long>(bytes));
        digits();
        values(bytes == 16);
        preserved();
    }
    return failed != 0;
}
#else
int main() { return 0; }
#endif
