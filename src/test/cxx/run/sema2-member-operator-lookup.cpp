/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.match.oper]/3.2: the unqualified lookup of an operator ignores the
   member functions it finds; a namespace's operator stays a candidate */
struct V { int x; };
int operator-(V a, V b) { return a.x - b.x; }
struct P {
    int v;
    P &operator+=(int n) { v += n; return *this; }
    int operator-(int n) { return v - n; }
    int bump(V a, V b) { *this += 2; return (*this - 1) + (a - b); }
};
int main() {
    P p;
    p.v = 1;
    V a, b;
    a.x = 9;
    b.x = 4;
    return p.bump(a, b) == 7 ? 0 : 1;
}
