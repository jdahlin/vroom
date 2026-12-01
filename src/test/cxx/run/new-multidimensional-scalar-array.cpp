// [expr.new]/6: multidimensional array new of a bounded scalar array typedef
// (e.g. new Row[4] where using Row = int[8]).

using Row = int[8];

int main() {
    Row *t = new Row[4];
    t[3][7] = 42;
    int v = t[3][7];
    delete[] t;
    if (v != 42)
        return 1;
    return 0;
}
