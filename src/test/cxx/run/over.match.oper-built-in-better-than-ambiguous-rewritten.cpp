/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.best]/3: the built-in operator is chosen where it is better than each of several candidates none of
// which is best (WTF's Checked against LayoutUnit's operator<=>)
extern "C" int printf(const char *, ...);
struct Count { unsigned long n; operator unsigned long() const { return n; } };
struct Unit { Unit(int i) : m(i) {} int m; };
int operator<=>(const Unit &, int) { return 7; }
int operator<=>(const Unit &, double) { return 7; }
bool more(Count c, unsigned long n) { return c > n; }
int main() { printf("%d %d %d\n", more({5}, 3), more({3}, 5), Unit(1) > 2); }
