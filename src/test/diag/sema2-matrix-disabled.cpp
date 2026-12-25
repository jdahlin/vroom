/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_matrix_type]: without -fenable-matrix; the attribute makes no
   type, a template's calls are looked at when it is instantiated. */
using Matrix = int __attribute__((matrix_type(3, 3)));
static_assert(__is_same(Matrix, int));

template <class T> T transposed(T &value)
{
    return __builtin_matrix_transpose(value);
}
template <class T> void loaded(T *from)
{
    __builtin_matrix_column_major_load(from, 9, 4, 10);
}
template <class T> void never(T *from)
{
    __builtin_matrix_column_major_load(from, 9, 4, 10);
}
void calls(int *to, int value)
{
    transposed(value);
    loaded(to);
    __builtin_matrix_column_major_store(value, to, 1);
}
