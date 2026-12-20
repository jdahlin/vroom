/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.init]/16 direct-initialization by ( expression ),
   [dcl.init.list]/3.9 list-initialization by { element } and = { element },
   /3.11 value-initialization by {}: zero ([dcl.init]/6); constants that
   fit are no narrowing ([dcl.init.list]/7) */
int g{7};
double gd{};
int differs(long got, long want) { return got != want; }
int main()
{
    int i(3);
    int j{4};
    int k = {5};
    int z{};
    double d{};
    float f{1};
    char c{'a'};
    unsigned char u{255};
    long l(2.0f + 0.5f);
    bool b{};
    int *p{};
    int *q{&i};
    bool null_p = p;
    bool set_q = q;
    int &r{i};
    const int &cr(j);
    return differs(i, 3) + differs(j, 4) + differs(k, 5) + differs(z, 0) +
           (d != 0) + (f != 1) + differs(c, 'a') + differs(u, 255) +
           differs(l, 2) + b + null_p + !set_q + differs(r, 3) +
           differs(cr, 4) + differs(g, 7) + (gd != 0);
}
