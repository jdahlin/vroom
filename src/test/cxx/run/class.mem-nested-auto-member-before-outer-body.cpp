// [class.mem]/6: the member function bodies of a class and of its nested
// classes are analysed in the order they are written (clang at the
// outermost class's closing brace): a nested class's member with a deduced
// return type is known to a later body of the enclosing class (V8's
// turboshaft LoadOp::Kind, whose auto operator<=> LoadOp::operator< uses).

struct Op {
    struct Kind {
        int a;
        auto twice() const { return a * 2; }
    };
    Kind kind;
    int doubled() const { return kind.twice(); }
};

int main()
{
    Op op{{21}};
    if (op.doubled() != 42)
        return 1;
    return 0;
}
