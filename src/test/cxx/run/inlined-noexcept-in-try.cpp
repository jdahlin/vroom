/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: at -O0 vcc names the personality directly, clang
   through DW.ref, and clang names its exception tables */
// [except.terminate]: a call in the body of an inlined noexcept function inside a try block of the caller
// is covered by the terminate pad, not by the caller's handlers (libstdc++'s _Rb_tree::_M_create_node)
extern "C" void abort();
extern "C" void _exit(int);
extern "C" int printf(const char *, ...);
int counter;
[[gnu::noinline]] int may_throw(int v)
{
    if (v < 0)
        throw v;
    return v;
}
[[gnu::always_inline]] inline int quiet(int v) noexcept
{
    return may_throw(v) + 1;
}
[[gnu::always_inline]] inline int loud(int v)
{
    return may_throw(v) + 1;
}
struct D {
    ~D() { counter++; }
};
int in_try(int v)
{
    try {
        D d;
        return quiet(v) + loud(v);
    } catch (int) {
        return -1;
    }
}
int outer_catch(int v)
{
    try {
        return loud(v);
    } catch (int e) {
        return e;
    }
}
int main()
{
    if (in_try(1) != 4)
        return 1;
    if (counter != 1)
        return 2;
    if (outer_catch(-5) != -5)
        return 3;
    return 0;
}
