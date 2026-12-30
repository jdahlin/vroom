// promote-again (vir/pass/slot-promotion.cpp): a class of four floats computed as a vector on two
// paths and returned as two f64 is a value: each half is taken out of the vector.
// PASSES: -promote-simplified
// ROW: promote-again
// LEVEL: -O1
// TARGETS: x64
// FLAGS: -fno-inline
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
