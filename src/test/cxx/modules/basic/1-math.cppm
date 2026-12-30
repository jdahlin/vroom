export module math.integers;
export int add(int a, int b) { return a + b; }
export int offset = 3;
export const int step = 4;
export inline int twice(int x) { return 2 * x; }
int hidden(int x) { return x - offset; }
export int through(int x) { return hidden(x) + step; }
export namespace shapes {
struct Point {
    int x, y;
    int sum() const { return x + y; }
};
enum class Side { Left = 1, Right = 2 };
}
export int from_implementation(int);
int module_linkage(int);
