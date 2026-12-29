/* A pointer to member function is a composite of one or two words by its class's
 * inheritance: in one general register, or two.  Its adjustment is in bytes: not
 * doubled, as the Itanium ABI's is on arm64 to mark a virtual function.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -std=c++20
 * MATCH: "?after_one@@YAHP8A@@EAAHXZH@Z": \tmov\tx0, x1\n
 * MATCH: "?after_two@@YAHP8Both@@EAAHXZH@Z": \tmov\tx0, x2\n
 * MATCH: "?of_second@@YAP8Both@@EAAHXZXZ": \tmov\tx1, #0x4\n
 */
struct A {
    int a;
    int f();
};
struct B {
    int b;
    int g();
};
struct Both : A, B {
};
int after_one(int (A::*)(), int n)
{
    return n;
}
int after_two(int (Both::*)(), int n)
{
    return n;
}
int (Both::*of_second())()
{
    return &B::g;
}
