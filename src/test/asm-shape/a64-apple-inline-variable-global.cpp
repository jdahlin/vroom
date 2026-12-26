/* An inline variable is a weak definition that is also global (.globl), so
 * that the linker merges the copies of every translation unit; without
 * .globl it stays local and ld64 reports a duplicate symbol.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z1fi: (.*\n)*?\tadrp\tx\d+, _tbl@GOTPAGE\n
 */
struct A {
    int v[4];
};
inline constexpr A tbl = {{1, 2, 3, 4}};
int f(int i)
{
    return tbl.v[i];
}
