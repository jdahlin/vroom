/* diag-vxx-flags: -std=c++20 -fsema2 -fenable-matrix */
/* [ext:clang_matrix_type]: the types matrix_type(R, C) makes, and what it is
   refused on. */
typedef float __attribute__((matrix_type(2, 3))) Six;
using Four = double __attribute__((matrix_type(4, 1)));
static_assert(sizeof(Six) == 24 && alignof(Six) == 4 && sizeof(Four) == 32);
static_assert(!__is_same(Six, Four) && !__is_array(Six));
static_assert(__is_same(Six, float __attribute__((matrix_type(2, 3)))));
static_assert(__is_trivially_copyable(Six));
struct Holds {
    Six matrix;
    int after;
};
static_assert(__builtin_offsetof(Holds, after) == 24);

template <class T> struct Show;
Show<Six> show;

using Zero = int __attribute__((matrix_type(0, 1)));
using One = int __attribute__((matrix_type(1)));
using OfBool = bool __attribute__((matrix_type(1, 1)));
using ManyRows = int __attribute__((matrix_type(1048576, 1)));
using ManyColumns = int __attribute__((matrix_type(1, -1)));
int variable;
using Variable = int __attribute__((matrix_type(1, variable)));
using Floating = int __attribute__((matrix_type(2, 1.0)));
int object __attribute__((matrix_type(1, 1)));
__attribute__((matrix_type(1, 1))) int leading;
