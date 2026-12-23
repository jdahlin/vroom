/* cxx-run-flags: -std=c++20 -fsema2 -fno-exceptions */
/* cxx-run-requires: os!=windows */
/* sema2: [ext:gnu_no_exceptions]: a system header's try and throw compile
   with -fno-exceptions: the try block's body runs alone */
extern "C" int printf(const char *, ...);
# 100 "system.h" 3
inline int guarded(int x)
{
    try {
        return x;
    } catch (...) {
        return -1;
    }
}
template <class T> T tried(T x)
{
    try {
        return x;
    } catch (int) {
        return T();
    }
}
/* (the run time is not linked: nothing emitted throws) */
inline void thrown()
{
    throw 1;
}
# 300 "sema2-no-exceptions-system.cpp"
int main()
{
    printf("%d %d\n", guarded(3), tried(4));
}
