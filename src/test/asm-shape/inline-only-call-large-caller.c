/* A static function's only call is inlined in a caller that has stopped growing: the copy takes the function's place.
 *
 * Why: CPython's interpreter loop is 45,000 instructions of VIR when its calls are inlined, above the 40,000 at which a
 * caller stops growing, and the frame a coroutine starts with was copied and pushed by calls (_PyFrame_Copy,
 * _PyFrame_PushTrampolineUnchecked), which clang has inlined.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: large: ^\t(call|callq|jmp)\tcopy: 0
 */
struct frame {
    long *top, slot[8];
};
extern volatile int sink;
static void copy(const struct frame *from, struct frame *to)
{
    long n = from->top - from->slot;
    to->top = to->slot + n;
    for (long i = 0; i < n; i++) {
        long v = from->slot[i];
        if ((v & 3) == 1 && v != 1) {
            int *count = (int *)(v & ~1l);
            if (*count >= 0)
                ++*count;
            v &= ~1l;
        }
        to->slot[i] = v ^ from->slot[7] * 3;
        to->slot[(i * 5) & 7] += v * 7 + (v >> 9) * from->slot[(i + 3) & 7];
        to->slot[(i * 3) & 7] -= v * 11 + (v >> 5) * from->slot[(i + 5) & 7];
        to->slot[(i * 7) & 7] ^= v * 13 + (v >> 3) * from->slot[(i + 1) & 7];
    }
}
#define A(n) case n: sink = sink * 3 + n; sink ^= sink >> 3; sink += sink << 5; sink ^= sink >> 7; break;
#define B(n) A(n) A(n + 1) A(n + 2) A(n + 3) A(n + 4) A(n + 5) A(n + 6) A(n + 7)
#define C(n) B(n) B(n + 8) B(n + 16) B(n + 24) B(n + 32) B(n + 40) B(n + 48) B(n + 56)
#define D(n) C(n) C(n + 64) C(n + 128) C(n + 192) C(n + 256) C(n + 320) C(n + 384) C(n + 448)
void large(int i, const struct frame *from, struct frame *to)
{
    switch (i) {
        D(0) D(512) D(1024) D(1536) D(2048) D(2560)
    case 5000:
        copy(from, to);
        break;
    }
}
