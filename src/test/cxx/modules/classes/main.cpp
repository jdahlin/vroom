// [impl.clang]: the virtual tables and member functions of a module's class are in its unit's object
import shapes;
int use_later();
struct Rectangle : Shape {
    int area() const override { return 6; }
};
int main() {
    Square s(5);
    s.grow();
    const Shape &shape = s;
    if (shape.area() != 36 || shape.scaled(2) != 72) return 1;
    Rectangle r;
    if (static_cast<const Shape &>(r).scaled(3) != 18) return 2;
    if (Square::made != 11) return 3;
    if (use_later() != 21) return 4;
    return 0;
}
