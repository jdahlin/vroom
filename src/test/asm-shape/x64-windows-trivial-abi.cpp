/* [ext:clang_attributes] trivial_abi for Windows: an argument is its bytes in a register and the
 * function destroys it; a result is in memory all the same, as clang has it
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: "?take@@YAHUS@@@Z": callq\t"\?\?1S@@QEAA@XZ"
 * NO-MATCH: "?give@@YAHXZ": \?\?1S@@
 * MATCH: "?give@@YAHXZ": movl\t\$5, %ecx
 * MATCH: "?make@@YA?AUS@@XZ": movl\t\$7, \(%rcx\)
 */
struct __attribute__((trivial_abi)) S {
    S(int v) : v(v) {}
    S(const S &);
    ~S();
    int v;
};
int take(S s)
{
    return s.v;
}
int other(S);
int give()
{
    return other(5);
}
S make()
{
    return 7;
}
