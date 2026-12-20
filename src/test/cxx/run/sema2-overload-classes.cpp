/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.ics.ref]/1: a class argument binds directly to a reference to its
   class, an identity; [over.best.ics]/6: to a parameter of its class, an
   identity; a class converts to no int (the model's classes declare no
   conversion function), so f(int) is no viable function for it */
struct S {
    int x;
};
struct T {
    int y;
};

int f(const S &s) { return s.x; }
int f(int i) { return i + 100; }
int g(S s) { return s.x + 1; }
int g(T t) { return t.y + 2; }
int h(S &) { return 3; }
int h(const S &) { return 4; }
S make()
{
    S r;
    r.x = 5;
    return r;
}

int main()
{
    S s;
    s.x = 7;
    S nine;
    nine.x = 9;
    const S &c = nine;
    T t;
    t.y = 11;
    return (f(s) - 7) + (f(1) - 101) + (g(s) - 8) + (g(t) - 13) +
           (h(s) - 3) + (h(c) - 4) + (f(make()) - 5);
}
