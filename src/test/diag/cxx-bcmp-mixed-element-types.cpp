/* [ext:clang_builtin_functions] bcmp compares the bytes of both objects:
   arrays of different element types are no constant */
/* diag-flags: -std=c++20 */
constexpr char a[] = {1, 2};
constexpr int b[] = {1, 2};
static_assert(__builtin_bcmp(a, b, 2) != 0);
