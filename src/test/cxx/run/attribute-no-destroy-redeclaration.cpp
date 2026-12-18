// [impl.clang] no_destroy: a later declaration keeps the attribute of an
// earlier one, so the private destructor is not named by the definition;
// empty argument clauses of the flag attributes are accepted, a dynamically
// initialized local static makes no destruction registration
struct X {
    X() {}

private:
    ~X();
};

[[clang::no_destroy]] extern X x;
X x;

struct Y {
    Y(int v) : value(v) {}
    ~Y() {}
    int value;
};

int make()
{
    return 4;
}

int use()
{
    [[clang::no_destroy()]] static Y y(make());
    return y.value;
}

[[clang::preserve_most()]] int preserved(int v)
{
    return v + 1;
}

int main()
{
    if (use() != 4)
        return 1;
    if (preserved(1) != 2)
        return 2;
    return 0;
}
