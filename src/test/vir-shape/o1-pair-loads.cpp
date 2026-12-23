// pair-loads (vir/pass/pair-loads.cpp): a class of two floats read as 8 bytes is made of the two
// values, so that its slot is promoted.
// Why: Skia's skvx::Vec<2, float>(t): two 4-byte stores do not forward to an 8-byte load.
// ROW: pair-loads
// LEVEL: -O1
// TARGETS: x64
// STAGE: promote-again
// CHECK: joined: = vinsert v
// COUNT: joined: = load: 0
struct Pair { float x, y; };
extern "C" Pair joined(float x, float y)
{
    Pair p;
    p.x = x;
    p.y = y;
    return p;
}
