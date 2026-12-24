// pair-loads (vir/pass/pair-loads.cpp): a class of two ints read as 8 bytes is made of the two
// values, so that its slot is promoted.  (Two floats are slot-halves' too: o1-slot-halves.cpp.)
// Why: two 4-byte stores do not forward to an 8-byte load.
// ROW: pair-loads
// LEVEL: -O1
// TARGETS: x64
// STAGE: pair-loads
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
