//% flags -std=c++20 -Wall
void use(const char *, ...);
void f(int x)
{
    (decltype(use("text", x))(), __builtin_abort());
    (void(), x++);
    (x, x++);
}
