/* [impl.clang], Microsoft's ABI: a constructor that is not the most derived
 * object's makes no virtual base, so it does not destroy the temporary that the
 * base's default member initializer binds either (clang does).
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "??0D@@QEAA@XZ": \?body@@YAXXZ"\n\taddq\t\$32, %rsp\n\ttestl\t[^\n]*\n\tje\t
 */
struct L {
    char c;
    L(char c);
    ~L();
};
struct H {
    const L &l;
};
struct A {
    H h = {'a'};
};
void body();
struct D : virtual A {
    D();
};
D::D() : A{}
{
    body();
}
