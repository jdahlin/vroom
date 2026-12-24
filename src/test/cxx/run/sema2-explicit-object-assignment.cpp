/* cxx-run-flags: -std=c++23 -fsema2 */
/* P0847R7: an operator= with an explicit object parameter: the object is its first argument, which a template's parameter is deduced from too */
struct Value {
    int v = 0;
    template <class T> Value &operator=(this Value &self, T t) { self.v = t + 1; return self; }
};
struct Deduced {
    int v = 0;
    template <class Self> Self &operator=(this Self &self, long t) { self.v = static_cast<int>(t) * 2; return self; }
};
struct Plain {
    int v = 0;
    Plain &operator=(this Plain &self, int t) { self.v = t; return self; }
};
int main() {
    Value value;
    (value = 4).v++;
    if (value.v != 6) return 1;
    Deduced deduced;
    deduced = 3L;
    if (deduced.v != 6) return 2;
    Plain plain;
    plain = 9;
    if (plain.v != 9) return 3;
    return 0;
}
