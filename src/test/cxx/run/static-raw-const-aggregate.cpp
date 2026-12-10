// A const aggregate with a constant initializer is raw data; reads of its
// elements and members still fold and run.  Bit-fields are written at their
// bit offsets.
struct P { int a; long b; };
static const int table[4] = {3, 5, 7, 11};
static const P pair = {13, 17};
const int exported[2] = {19, 23};
struct C { const int k; int v; };
static C cm = {29, 31};
struct Bits { unsigned a : 3; unsigned b : 5; int c : 4; long d; };
static Bits bits = {5, 17, -3, 99};

int pick(int i) { return table[i & 3]; }
int const_member() { return cm.k + cm.v; }
int bit_fields() {
    return bits.a == 5 && bits.b == 17 && bits.c == -3 && bits.d == 99;
}

int main() {
    int sum = table[2] + static_cast<int>(pair.b) + exported[1] + pick(3);
    if (sum != 7 + 17 + 23 + 11)
        return 1;
    if (!bit_fields())
        return 2;
    if (const_member() != 60)
        return 3;
    return 0;
}
