// [class.virtual]/16: only a qualified-id suppresses the virtual call:
// not [stmt.ranged]/1's range.begin(), which no one writes, nor a member
// named in parentheses
int arr[3] = {1, 2, 3};

struct Base {
    virtual int *begin() { return arr; }
    virtual int *end() { return arr + 3; }
    virtual int one() { return 1; }
};

struct Derived : Base {
    int *end() override { return arr + 2; }
    int one() override { return 2; }
};

int sum(Base &b)
{
    int n = 0;
    for (int x : b)
        n += x;
    return n;
}

int parenthesized(Base &b)
{
    return (b.one)() + ((b.one))() * 10 + (b.Base::one)() * 100;
}

int main()
{
    Base b;
    Derived d;
    if (sum(b) != 6 || sum(d) != 3)
        return 1;
    if (parenthesized(d) != 122)
        return 2;
    return 0;
}
