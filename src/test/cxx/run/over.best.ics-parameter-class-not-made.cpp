/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.best.ics]/4: no user-defined conversion to a converting constructor's
// parameter is considered, so the parameter's class is not instantiated
// ([temp.inst]/2): WTF's ValueOrReference<String>, String incomplete here
extern "C" int printf(const char *, ...);
struct String;
template <class T> struct Either { Either(const T &); T value; const T &of; };
struct Bytes { int n; };
struct View { View(const Either<String> &); View(const char *); };
struct Text {
    int find(Bytes b, int start = 0) { return b.n + start; }
    int find(View, int = 0) { return -1; }
    int ask(Bytes b) { return find(b, 2); }
};
int fill(char, Bytes b) { return b.n; }
int fill(View, View) { return -1; }
struct Base { int b = 7; };
template <class T> struct Derived : Base { T t; };
struct Taker { int got; Taker(const Base &b) : got(b.b) {} };
int take(Taker t) { return t.got; }
int through(Derived<int> &d) { return take(d); }
int main() { Derived<int> d; printf("%d %d %d\n", fill('a', Bytes{5}), Text().ask({40}), through(d)); }
