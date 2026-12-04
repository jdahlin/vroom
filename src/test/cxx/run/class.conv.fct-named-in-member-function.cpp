// [class.conv.fct]/1 with [class.mfct.non-static]/2: a conversion function
// called by its conversion-function-id unqualified in a member function,
// (*this).operator T(), and through a class member access, in a class with
// more than one conversion function (llvm's MemProfContextDisambiguation
// CallInfo: if (!operator bool()) ...)
template <class T> struct Info {
    T *first;
    unsigned second;
    explicit operator bool() const { return (bool)this->first; }
    operator unsigned() const { return second; }
    int describe() const
    {
        if (!operator bool())
            return -1;
        return operator unsigned() + 1;
    }
};
struct Plain {
    int v;
    operator int() const { return v * 2; }
    operator long() const { return v * 3; }
    int twice() const { return operator int(); }
};

int main()
{
    int x = 3;
    Info<int> none{nullptr, 4}, some{&x, 4};
    Plain p{5};
    if (none.describe() != -1 || some.describe() != 5 || p.twice() != 10)
        return 1;
    if (!some.operator bool() || some.operator unsigned() != 4 ||
        p.operator long() != 15)
        return 2;
    return 0;
}
