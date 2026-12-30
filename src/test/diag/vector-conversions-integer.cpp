/* diag-vxx-flags: -flax-vector-conversions=integer */
/* [ext:gnu_vector_size]: vectors of integers convert to each other, no vector
   of another element type does; the same lanes and element are one type */
typedef int ints __attribute__((vector_size(16)));
typedef int extended __attribute__((ext_vector_type(4)));
typedef float floats __attribute__((vector_size(16)));
typedef short shorts __attribute__((vector_size(16)));
shorts integers(ints value) { return value; }
extended same(ints value) { return value; }
floats mixed(ints value) { return value; }
