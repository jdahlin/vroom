/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* (not on Windows: sema2 passes and returns no class with a destructor by
   value in the Microsoft ABI) */
// [ext:gnu_conditional_omitted] a ?: b of a class with a destructor.
extern "C" int printf(const char *, ...);

static int calls;

struct Flag {
    static int made, gone;
    int value;
    Flag(int v) : value(v) { ++made; }
    Flag(const Flag &other) : value(other.value) { ++made; }
    ~Flag() { ++gone; }
    explicit operator bool() const { return value != 0; }
};
int Flag::made;
int Flag::gone;

Flag flag(int v) { return ++calls, Flag(v); }

int main()
{
    volatile int zero = 0;
    {
        Flag taken = flag(1) ?: Flag(2);
        Flag other = flag(zero) ?: Flag(3);
        printf("%d %d %d\n", taken.value, other.value, calls);
    }
    printf("%d %d\n", Flag::made - Flag::gone, Flag::gone > 2);
}
