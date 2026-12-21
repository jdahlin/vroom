/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.param]/12 default template-arguments: of a class
   template, one naming an earlier parameter (U = T), a non-type one, and
   all, some or none written ([temp.arg]/4); of a function template, a
   parameter no argument deduces ([temp.deduct]/5) and one after explicit
   arguments.  The exit status is the number of wrong values */
template <class T, class U = T, int N = 3> struct Pair {
    T t;
    U u;
    int size() const { return N; }
};
template <class T = long> T make(int x) { return T(x); }
template <class T, int Scale = 10> T scaled(T x) { return x * Scale; }
int main() {
    int wrong = 0;
    Pair<char> a;
    wrong += a.size() != 3;
    Pair<char, int> b;
    wrong += b.size() != 3;
    Pair<char, int, 7> c;
    wrong += c.size() != 7;
    wrong += sizeof(make(3)) != sizeof(long);
    wrong += scaled(3) != 30;
    wrong += scaled<int, 2>(3) != 6;
    return wrong;
}
