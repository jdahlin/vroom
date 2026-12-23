/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes], [ext:clang_diagnose_if]: as glibc's fortified
   headers write them, pass_object_size of a constant expression and
   diagnose_if's message in parentheses */
#define LEVEL 2
int sized(void *const p __attribute__((__pass_object_size__(LEVEL > 1))))
    __attribute__((__overloadable__))
{
    return __builtin_object_size(p, 1);
}
#define WARN(n) (n > 100), ("too " "big"), "warning"
int checked(int n) __attribute__((__diagnose_if__(WARN(n))));
int checked(int n)
{
    return n;
}

int main()
{
    char four[4];
    return sized(four) != 4 || checked(1) != 1;
}
