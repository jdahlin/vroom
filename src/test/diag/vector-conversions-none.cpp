/* diag-vxx-flags: -fno-lax-vector-conversions */
/* [ext:gnu_vector_size]: a vector converts to no other type, but one of the
   same lanes and element */
typedef int ints __attribute__((vector_size(16)));
typedef int extended __attribute__((ext_vector_type(4)));
typedef float floats __attribute__((vector_size(16)));
typedef short shorts __attribute__((vector_size(16)));
shorts integers(ints value) { return value; }
extended same(ints value) { return value; }
floats mixed(ints value) { return value; }
