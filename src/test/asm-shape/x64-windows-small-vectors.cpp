/* Vectors of less than 16 bytes at a call, as clang's: several lanes are an argument by the address of a copy
 * aligned to 16 bytes, which clang's callee loads with movaps, and a result in xmm0; one lane is its scalar.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * TEXT: two_ints: movsd\t\(%rdx\), %xmm0
 * TEXT: two_floats: movsd\t\(%rdx\), %xmm0
 * TEXT: four_chars: movss\t\(%rdx\), %xmm0
 * TEXT: one_int: movl\t%edx, %eax
 * TEXT: one_float: movaps\t%xmm1, %xmm0
 * TEXT: pass: leaq\t-16\(%rbp\), %rcx
 */
template <class T, int N> using Vector = T __attribute__((ext_vector_type(N)));
#define SECOND(name, T, N)                                                                                    \
    extern "C" Vector<T, N> name(Vector<T, N>, Vector<T, N> second)                                          \
    {                                                                                                         \
        return second;                                                                                        \
    }
SECOND(two_ints, int, 2)
SECOND(two_floats, float, 2)
SECOND(four_chars, char, 4)
SECOND(one_int, int, 1)
SECOND(one_float, float, 1)
extern "C" void take(Vector<char, 2>);
extern "C" void pass(Vector<char, 2> *from)
{
    take(*from);
}
