// promote-again: a pattern filled lane by lane is stored from a register.
// Why: sixteen 16-bit lanes are too many fields for the first promotion, and the vectors that
// merge-slot-stores makes of them came after the last division of copies: the object stayed in the frame, and
// each round of Skia's memset16 loaded 32 bytes that two stores of 16 had written, a wait for the
// cache every time (2.9 times clang's cycles for 256 elements).
// ROW: promote-again
// TARGETS: x64
// LEVEL: -O1
// STAGE: promote-again
// COUNT: fill: memcpy: 0
// CHECK-NOT: fill: slot $
struct alignas(32) Pattern {
    unsigned short lane[16];
};
extern "C" void fill(unsigned short *p, unsigned short x, int count)
{
    Pattern w;
    w.lane[0] = x, w.lane[1] = x, w.lane[2] = x, w.lane[3] = x;
    w.lane[4] = x, w.lane[5] = x, w.lane[6] = x, w.lane[7] = x;
    w.lane[8] = x, w.lane[9] = x, w.lane[10] = x, w.lane[11] = x;
    w.lane[12] = x, w.lane[13] = x, w.lane[14] = x, w.lane[15] = x;
    while (count >= 16) {
        __builtin_memcpy(p, &w, sizeof w);
        p += 16;
        count -= 16;
    }
}
