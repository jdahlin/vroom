// [module.import]/7: the exported names of an imported interface unit
import math.integers;
// not math.integers's, which exports no such name
static int hidden(int x) { return x + 1000; }
int main() {
    if (add(2, 3) != 5) return 1;
    offset = 5;
    if (twice(4) != 8) return 2;
    if (through(10) != 9) return 3;
    shapes::Point p{3, 4};
    if (p.sum() != 7) return 4;
    if (static_cast<int>(shapes::Side::Right) != 2) return 5;
    if (from_implementation(8) != 60) return 6;
    if (hidden(1) != 1001) return 7;
    int bound[step];
    if (sizeof bound != 4 * sizeof(int)) return 8;
    return 0;
}
