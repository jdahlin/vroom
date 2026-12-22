/* [expr.const], [basic.start.static]/2: objects of constant evaluation and
   the static data made of them: unions by their active member, addresses
   with offsets, virtual calls, objects modified in a constexpr function */
struct Shape {
    int id;
    constexpr explicit Shape(int id) : id(id) {}
    constexpr virtual int area() const { return id; }
};
struct Square : Shape {
    int side;
    constexpr explicit Square(int side) : Shape(1), side(side) {}
    constexpr int area() const override { return side * side; }
};

union Cell {
    int whole;
    unsigned char small;
    constexpr Cell() : whole(0) {}
};

struct Node {
    const Node *next;
    const int *value;
    const char *name;
    Cell cell;
    unsigned low : 3, high : 9;
    constexpr Node(const Node *next, const int *value, const char *name)
        : next(next), value(value), name(name)
    {
        low = 5;
        high = 300;
        cell.small = 7;
        high += low;
    }
};

struct Pair {
    int first, second;
};
static constexpr Pair pair = {30, 41};
static constexpr Node last(nullptr, &pair.second, "last");
const Node first(&last, &pair.first, &"first"[2]);
constexpr Square square(9);
constexpr const Shape &shape = square;
static_assert(shape.area() == 81 && shape.id == 1);

constexpr int digits(const char *text)
{
    int n = 0;
    do {
        switch (*text) {
        case '\0':
            return n;
        case '-':
            continue;
        default:
            n = n * 10 + (*text - '0');
        }
    } while (*++text);
    return n;
}
static_assert(digits("12-34") == 1234);

constexpr void swap(int &a, int *b)
{
    int kept = a;
    a = *b;
    *b = kept;
}
constexpr Pair swapped(Pair p)
{
    swap(p.first, &p.second);
    return p;
}
constexpr Pair other = swapped(pair);
static_assert(other.first == 41 && other.second == 30);

int main()
{
    if (*first.value != 30 || first.name[0] != 'r' || first.cell.small != 7)
        return 1;
    if (first.low != 5 || first.high != 305)
        return 2;
    if (*first.next->value != 41 || first.next != &last || last.next)
        return 3;
    constexpr Pair local = swapped(other);
    constexpr const int *second = &pair.second;
    if (local.first != 30 || local.second != 41 || *second != 41)
        return 4;
    if (shape.area() != 81)
        return 5;
    return 0;
}
