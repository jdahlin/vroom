/* cxx-run-flags: -std=c++20 -fsema2 */
/* [conv.prom]/4, [over.ics.rank]/4.2: an enumeration of a fixed underlying
   type, bool or unsigned char, promotes to it, and the overload of that
   type wins; the conversions apply the same classification */
enum E : bool { a, b };
enum F : unsigned char { c = 200 };
int f(int) { return 1; }
int f(bool) { return 2; }
int g(int) { return 1; }
int g(unsigned char) { return 2; }
int main()
{
    bool t = b;
    int n = b;
    E e = b;
    return f(a) * 1000 + g(c) * 100 + t * 10 + n + static_cast<bool>(e) != 2212;
}
