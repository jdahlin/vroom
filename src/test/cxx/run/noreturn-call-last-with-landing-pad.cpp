/* a function whose last statement calls a noreturn function, after a call
   that may throw with a temporary to destroy: the block after the noreturn
   call is closed before the landing pads (doctest's trailingBytes, whose
   DOCTEST_INTERNAL_ERROR throws a std::logic_error) */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels (.Lvcclsda, .Lvcc_personality), clang -O0 with symbols
   (GCC_except_table, DW.ref.__gxx_personality_v0) */
/* nothing throws, and the test links no C++ runtime */
extern "C" {
void __gxx_personality_v0() {}
void _Unwind_Resume() {}
}
int destroyed = 0;
struct Error {
    const char *what;
    Error(const char *w);
    ~Error() { destroyed++; }
};
/* (through a pointer: a constructor the compiler cannot see does not throw) */
void (*volatile hook)() = nullptr;
Error::Error(const char *w) : what(w)
{
    if (hook)
        hook();
}
[[noreturn]] __attribute__((noinline)) void fail(const Error &)
{
    __builtin_trap();
}
namespace {
unsigned long trailing(unsigned char c)
{
    if ((c & 0xE0) == 0xC0)
        return 2;
    if ((c & 0xF0) == 0xE0)
        return 3;
    fail(Error("bad"));
}
} // namespace
int main()
{
    if (trailing(0xC3) != 2 || trailing(0xE2) != 3)
        return 1;
    return destroyed;
}
