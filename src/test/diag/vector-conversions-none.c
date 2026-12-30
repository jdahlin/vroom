/* -flax-vector-conversions=none: a vector converts to no other
   type */
//% flags -flax-vector-conversions=none
typedef int ints __attribute__((vector_size(16)));
typedef float floats __attribute__((vector_size(16)));
typedef short shorts __attribute__((vector_size(16)));
shorts integers(ints value) { return value; }
floats mixed(ints value) { return value; }
