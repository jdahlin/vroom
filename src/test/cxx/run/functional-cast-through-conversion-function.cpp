// T(x) of a class T without constructors from a class with a conversion
// function to T: the copy constructor's argument is x converted
// ([expr.type.conv]/2, [dcl.init]/17.6.3).
struct T1 {
    int v;
};
struct T2 : T1 {};
struct Cls {
    int n;
    operator T1() const
    {
        T1 t = {n * 2};
        return t;
    }
};
struct Ref {
    T1 held;
    operator T1 &() { return held; }
};
struct Derived {
    operator T2() const
    {
        T2 t;
        t.v = 9;
        return t;
    }
};

int main()
{
    Cls c = {21};
    if (T1(c).v != 42)
        return 1;
    if (static_cast<T1>(c).v != 42)
        return 2;
    Ref r;
    r.held.v = 7;
    if (T1(r).v != 7)
        return 3;
    Derived d;
    if (T1(d).v != 9)
        return 4;
    return 0;
}
