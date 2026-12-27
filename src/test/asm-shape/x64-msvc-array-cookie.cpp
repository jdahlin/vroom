/* [impl.clang], Microsoft's ABI: the count is at the start of the allocation,
 * as far before the elements as they are aligned; a sized operator delete[]
 * alone is no reason for one, and is given an element's size.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "?make@@YAPEAUWide@@_J@Z": \tmovq\t%\w+, \(%rax\)\n\tleaq\t16\(%rax\), %rax\n
 * MATCH: "?destroy@@YAXPEAUWide@@@Z": \tmovq\t-16\(%\w+\), %\w+\n
 * MATCH: "?free_sized@@YAXPEAUSized@@@Z": \tmovl\t\$4, %edx\n
 */
struct alignas(16) Wide {
    int x[4];
    ~Wide();
};
struct Sized {
    int x;
    void operator delete[](void *, decltype(sizeof 0));
};

Wide *make(long long n)
{
    return new Wide[n];
}

void destroy(Wide *p)
{
    delete[] p;
}

void free_sized(Sized *p)
{
    delete[] p;
}
