// promote (vir/pass/slot-promotion/copies.cpp): a memcpy of a whole register's bytes into a slot is a
// load and a store, and those are values.
// Why: Skia loads every vector through memcpy; the object stayed in the frame.
// PASSES: -promote-simplified,-promote-again,-promote-sunk
// ROW: promote
// LEVEL: -O1
// FLAGS: -fno-inline
// STAGE: promote
// COUNT: sum: memcpy: 0
// COUNT: sum: store: 0
extern "C" double sum(const char *p)
{
    double a, b;
    __builtin_memcpy(&a, p, sizeof a);
    __builtin_memcpy(&b, p + 9, sizeof b);
    return a + b;
}
