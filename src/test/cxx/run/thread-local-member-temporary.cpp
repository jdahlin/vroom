/* cxx-run-flags: -std=c++20 */
// [class.temporary]/6, [basic.stc.thread]: a temporary bound to a reference
// member of a thread_local object is the thread's: its address is no constant.
struct A {
    int &&r = 4;
};
struct B {
    A x, y;
};
thread_local B b = {{3}, {}};
int next()
{
    thread_local B kept = {{1}, {2}};
    return ++kept.x.r + kept.y.r;
}

int main()
{
    return b.x.r != 3 || b.y.r != 4 || next() != 4 || next() != 5;
}
