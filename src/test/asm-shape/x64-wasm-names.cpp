/* WebAssembly's export_name does not keep a function on another target.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20
 * LEVEL: -O2
 * NO-MATCH: before: unused
 */
extern "C" int before(int x)
{
    return x + 1;
}
__attribute__((export_name("a"))) static int unused_1() { return 5; }
[[clang::export_name("b")]] static int unused_2() { return 6; }
