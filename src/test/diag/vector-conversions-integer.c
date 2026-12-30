/* -flax-vector-conversions=integer: vectors of integers convert to each other, no vector of
   another element type does */
//% flags -flax-vector-conversions=integer
typedef int ints __attribute__((vector_size(16)));
typedef float floats __attribute__((vector_size(16)));
typedef short shorts __attribute__((vector_size(16)));
shorts integers(ints value) { return value; }
floats mixed(ints value) { return value; }
