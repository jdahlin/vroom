// A const aggregate with a constant initializer is raw data; reads of its
// elements and members still fold and run.
struct P { int a; long b; };
static const int table[4] = {3, 5, 7, 11};
static const P pair = {13, 17};
const int exported[2] = {19, 23};
int pick(int i) { return table[i & 3]; }
int main() {
    int sum = table[2] + static_cast<int>(pair.b) + exported[1] + pick(3);
    return sum == 7 + 17 + 23 + 11 ? 0 : 1;
}
struct C { const int k; int v; };
static C cm = {29, 31};
int const_member() { return cm.k + cm.v; }
