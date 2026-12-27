// slot-halves (vir/pass/slot-halves.cpp): a class of two floats that is passed whole and changed
// by its members has one width, so that it is in registers throughout the loop.
// Why: Skia's SkPoint moved along and mapped each round (MatrixBench's mappt): the load of 8 bytes
// waited for the store of 4, seven times clang's cycles.
// ROW: slot-halves
// LEVEL: -O1
// TARGETS: x64
// STAGE: promote-again
// CHECK: walk: = vinsert v
// COUNT: walk: = load: 0
struct Point { float x, y; };
extern "C" void take(Point p);
extern "C" void walk(Point p, int n)
{
    for (int i = 0; i < n; i++) {
        take(p);
        p.x += 1;
    }
}
