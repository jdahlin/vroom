/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.fct.default]/4: a function a friend declaration declares first is given its default arguments by later declarations */
struct B {
    int v;
    friend int g(B, int);
    friend int h(B, int, int);
};
int g(B, int = 3);
int h(B, int, int = 1);
int h(B, int = 20, int);
int g(B b, int n) { return b.v + n; }
int h(B b, int m, int n) { return b.v + m + n; }
int main() {
    B b{4};
    if (g(b) != 7 || g(b, 1) != 5)
        return 1;
    if (h(b) != 25 || h(b, 2) != 7 || h(b, 2, 3) != 9)
        return 2;
    return 0;
}
