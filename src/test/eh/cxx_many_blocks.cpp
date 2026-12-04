// A function with landing pads and more than 4096 blocks (a doctest case of nlohmann/json's tests,
// 6672 blocks): x86-64's lowering keeps a landing pad's call site action per block, as many as the
// function has.  Each step's guard is destroyed whether its call returns or throws.
int destroyed = 0;
long total = 0;
struct Guard {
    ~Guard() { destroyed++; }
};
static void add(long k)
{
    if (k == 1500)
        throw 7;
    total += k;
}
// (through a pointer: a call the compiler cannot see does not throw)
void (*volatile adder)(long) = add;

#define STEP(k)                                                                                    \
    if (x > (k)) {                                                                                 \
        Guard g;                                                                                   \
        adder(k);                                                                                  \
    }
#define STEP4(k) STEP(k) STEP(k + 1) STEP(k + 2) STEP(k + 3)
#define STEP16(k) STEP4(k) STEP4(k + 4) STEP4(k + 8) STEP4(k + 12)
#define STEP64(k) STEP16(k) STEP16(k + 16) STEP16(k + 32) STEP16(k + 48)
#define STEP256(k) STEP64(k) STEP64(k + 64) STEP64(k + 128) STEP64(k + 192)
#define STEP1024(k) STEP256(k) STEP256(k + 256) STEP256(k + 512) STEP256(k + 768)

__attribute__((noinline)) void many(long x)
{
    Guard outer;
    STEP1024(0)
    STEP1024(1024)
}

int main()
{
    many(1500);
    if (total != 1499L * 1500 / 2 || destroyed != 1501)
        return 1;
    total = 0;
    try {
        many(2048);
        return 2;
    } catch (int v) {
        if (v != 7)
            return 3;
    }
    // (steps 0..1500 and the outer guard)
    if (total != 1499L * 1500 / 2 || destroyed != 1501 + 1502)
        return 4;
    return 0;
}
