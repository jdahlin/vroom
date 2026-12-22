/* [namespace.udecl]/16: a class template specialization inherits its base's
   constructors, once; [expr.ref]/7: in a class with two bases of one type,
   a qualified data member is found through the class that names it;
   [over.match.oper]/2: the right operand of an overloaded assignment is
   evaluated before the left one. */
struct Root {
    int n;
    Root(int n) : n(n) {}
};
template <class T> struct Middle : Root {
    using Root::Root;
};
struct Left : Middle<int> {
    explicit Left(const Root &r) : Middle<int>(r.n + 1) {}
};
struct Right : Middle<long> {
    Right() : Middle<long>(30) {}
};
struct Both : Left, Right {
    Both() : Left(Root(6)) {}
    int left() const { return Left::n; }
    int right() const { return Right::n; }
};

struct Assigned {
    int value = 0;
    Assigned &operator=(int v)
    {
        value = v;
        return *this;
    }
};
int step;
Assigned target;
Assigned &object()
{
    step = step * 10 + 1;
    return target;
}
int number()
{
    step = step * 10 + 2;
    return 5;
}

int main()
{
    Both both;
    if (both.left() != 7 || both.right() != 30)
        return 1;
    object() = number();
    if (step != 21 || target.value != 5)
        return 2;
    return 0;
}
