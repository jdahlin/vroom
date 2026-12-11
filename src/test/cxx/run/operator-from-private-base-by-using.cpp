// An operator a using-declaration brings from a private base is called on
// the derived object: its object converts to the base regardless of the
// base's access ([class.access.base]/6).
struct S {
    int v;
    int operator+(int x) const { return v + x; }
};
struct T : private S {
    using S::operator+;
    explicit T(int x) { v = x; }
};

int main()
{
    T t(3);
    return (t + 4) - 7;
}
