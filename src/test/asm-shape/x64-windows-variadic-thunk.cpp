/* [class.virtual]: Microsoft's thunk of a variadic function moves `this` and jumps: every
 * argument stays where it is
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: "?sum@D@@$4PPPPPPPM@A@EAAHHZZ": \tjmp\t"\?sum@D@@UEAAHHZZ"\n
 */
struct Root {
    virtual int sum(int n, ...) = 0;
    int r;
};
struct D : virtual Root {
    D();
    int sum(int n, ...) override;
    int own;
};
D::D() {}
int D::sum(int n, ...)
{
    return own + n;
}
