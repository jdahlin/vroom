/* A weak function that nothing may define is at address 0, which a branch does
 * not reach from the image: it is called through a pointer, as clang does, and a
 * dllimport function through its import table entry.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: "?weak_call@@YAHXZ": \tldr\tx17, \[x17, :lo12:"\.refptr\.\?\?0Weak@@QEAA@XZ"\]\n(?:.*\n)*?\tblr\tx17\n
 * MATCH: "?import_call@@YAXXZ": \tldr\tx17, \[x17, :lo12:"?__imp_\?imported@@YAXXZ"?\]\n(?:.*\n)*?\tbr\tx1[67]\n
 */
struct Weak {
    __attribute__((weak)) Weak();
    int x;
};
int weak_call()
{
    Weak w;
    return w.x;
}
__declspec(dllimport) void imported();
void import_call()
{
    imported();
}
