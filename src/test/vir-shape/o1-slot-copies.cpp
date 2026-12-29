// slot-copies (vir/pass/slot-copies.cpp): a memcpy of a whole register's bytes into a slot is a
// load and a store, which promotion takes.
// Why: Skia loads every vector through memcpy; the object stayed in the frame.
// ROW: slot-copies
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
