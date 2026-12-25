/* [impl.clang], Microsoft's ABI: a class without virtual bases has one
 * constructor and one destructor symbol; the constructor returns `this`, and
 * the callee destroys a parameter of class type.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "??0A@@QEAA@H@Z": \tmovq\t%rcx, %rax\n
 * MATCH: "?take@@YAXUA@@@Z": "\?\?1A@@QEAA@XZ"
 */
struct A {
    int x;
    A(int);
    ~A();
};
extern int gone;

[[gnu::noinline]] A::A(int x) : x(x)
{
}

[[gnu::noinline]] A::~A()
{
    gone++;
}

void take(A)
{
}
