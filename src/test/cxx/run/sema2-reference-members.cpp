/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.mem] const and reference data members: a reference member
   holds the address of its object ([dcl.ref]), read and written through;
   const members from braced lists, default member initializers and
   constructors' mem-initializers; a copy of such a class */
struct Ref { int &r; const int c; };
struct Counter {
    int &total;
    const int step = 2;
    Counter(int &t) : total(t) {}
    void bump() { total += step; }
};
struct Holder { Ref ref; const double scale; };
static int read(const Ref &x) { return x.r + x.c; }
int main()
{
    int value = 5;
    Ref a{value, 10};
    a.r = 7;
    Ref b = a;
    b.r += 1;
    Counter counter(value);
    counter.bump();
    counter.bump();
    Holder h{{value, 1}, 2.5};
    int result = 0;
    result += (value != 12);
    result += 2 * (read(a) != 22);
    b.r = 40;
    result += 4 * (a.r != 40);
    value = 12;
    result += 8 * (h.ref.r + h.ref.c != 13);
    result += 16 * (static_cast<int>(h.scale * 2) != 5);
    return result;
}
