// slot-lanes (vir/pass/slot-lanes.cpp): a class of four floats computed as a vector on two paths
// and returned as two f64 is a value: the store on each path is of the whole, so each half is read
// out of it, and the slot is promoted.  Without the row the two loads of 8 bytes stay.
// ROW: slot-lanes
// LEVEL: -O1
// TARGETS: x64 arm64
// STAGE: promote-again
// CHECK-NOT: chosen: = load
// CHECK-NOT: chosen: store
// COUNT: chosen: = vextract : 2
typedef float F4 __attribute__((vector_size(16)));
struct Rect {
    float left, top, right, bottom;
};

extern "C" Rect chosen(bool sum, F4 a, F4 b)
{
    Rect r;
    if (sum) {
        F4 v = a + b;
        __builtin_memcpy(&r, &v, 16);
    } else {
        F4 v = a * b;
        __builtin_memcpy(&r, &v, 16);
    }
    return r;
}
