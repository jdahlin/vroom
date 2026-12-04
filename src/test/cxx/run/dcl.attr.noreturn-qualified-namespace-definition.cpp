// [dcl.attr.noreturn]/1: noreturn repeated on the definition of a
// namespace's function named by a qualified name (llvm-objdump's
// [[noreturn]] void objdump::reportError(...)), and on a member's
extern "C" [[noreturn]] void exit(int);
namespace report {
[[noreturn]] void fail(int code);
struct Checker {
    [[noreturn]] static void stop(int code);
};
} // namespace report

[[noreturn]] void report::fail(int code) { exit(code); }
[[noreturn]] void report::Checker::stop(int code) { exit(code + 1); }

int pick(int x)
{
    if (x > 0)
        return x;
    report::fail(x + 5);
}

int main(int argc, char **)
{
    if (pick(argc) != 1)
        report::Checker::stop(2);
    pick(-5);
}
