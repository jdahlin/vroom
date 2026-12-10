/* cxx-run-flags: -std=c++98 */
/* A return of a local of another class takes T(S&), not T(const S&), when
   the class also has a move constructor (CodeRabbit on #1208). */
extern "C" int printf(const char *, ...);
struct S {};
struct T {
    int w;
    T(T &&) : w(0) {}
    T(S &) : w(1) {}
    T(const S &) : w(2) {}
};
T f(S s) { return s; }
int main()
{
    printf("%d\n", f(S()).w);
    return 0;
}
