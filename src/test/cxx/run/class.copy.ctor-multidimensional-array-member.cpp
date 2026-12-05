// A member that is an array of arrays of a class with a non-trivial copy:
// the implicit copy constructor copies each element
// ([class.copy.ctor]/14, [dcl.array]/6); clang's
// SemaOpenMP copies VariableImplicitInfo's SetVector Mappings[A][B].
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int live;
struct V {
    int *p; int n;
    V() : p((int *)malloc(4)), n(0) { live++; }
    V(const V &o) : p((int *)malloc(4)), n(o.n) { live++; }
    ~V() { free(p); live--; }
};
struct Info {
    V a;
    V m[3][4];
    V s[2];
};
struct Holder { Info i; const Info &get() const { return i; } };
int use(const Holder &h) {
    Info c = h.get();
    int t = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) t += c.m[i][j].n;
    return t;
}
int main() {
    { Holder h; h.i.m[2][3].n = 5; if (use(h) != 5) return 1; }
    return live;
}
