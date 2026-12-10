/* The default of an earlier declaration stays (CodeRabbit on #1208). */
/* cxx-run-flags: -std=c++14 */
template<class T = int> extern int v;
template<class T> int v = 3;
int f() { return v<>; }
int main() { return f() - 3; }
