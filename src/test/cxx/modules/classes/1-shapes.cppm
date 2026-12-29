export module shapes;
export struct Shape {
    virtual ~Shape() {}
    virtual int area() const { return 0; }
    int scaled(int n) const { return area() * n; }
};
export struct Square : Shape {
    int side;
    Square(int side) : side(side) {}
    int area() const override { return side * side; }
    static int made;
    void grow();
};
int Square::made = 11;
export struct Later;
export int use(const Later &);
