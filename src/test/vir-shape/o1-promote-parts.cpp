// promote (vir/pass/slot-promotion.cpp): a class of two ints read as 8 bytes is made of the two
// values, so that its slot is promoted.  (Two floats: o1-promote-halves.cpp.)
// Why: two 4-byte stores do not forward to an 8-byte load.
// ROW: promote
// PASSES: -promote-simplified,-promote-again,-promote-sunk
// LEVEL: -O1
// TARGETS: x64
// STAGE: promote
// CHECK: joined: = shl v
// COUNT: joined: = load.8: 0
struct Pair { int x, y; };
extern "C" Pair joined(int x, int y)
{
    Pair p;
    p.x = x;
    p.y = y;
    return p;
}
