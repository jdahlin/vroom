/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:calls]: a class over 64 bytes is passed and returned in memory on
   every target, decided by its size before its fields are expanded (one
   of 100000 bytes is classified in constant time,
   a few of them on a 1 MB Windows stack); one of 64 bytes
   still by its fields */
struct Big {
    int first;
    char bytes[100000];
    int last;
};
struct Edge {
    double a, b, c, d, e, f, g, h;
};

int ends(Big b) { return b.first + b.last; }
Big through(Big b) { return b; }
double sum(Edge e) { return e.a + e.h; }

Big big;

int main()
{
    big.first = 2;
    big.last = 7;
    Edge e;
    e.a = 1.5;
    e.h = 2.5;
    Big copy = through(big);
    return (ends(big) - 9) + (copy.first - 2) + (copy.last - 7) +
           static_cast<int>(sum(e) - 4.0);
}
