/* [temp.expl.spec]/1: class specializations named qualified, and member
   classes of a class template specialized */
namespace N
{
template <class T> struct Kind {
    static constexpr int value = 1;
};
template <class T> struct Declared;
}
template <> struct N::Kind<int> {
    static constexpr int value = 2;
};
template <> struct ::N::Kind<char> {
    static constexpr int value = 3;
};
template <> struct N::Declared<int>;
template <> struct N::Declared<int> {
    int four = 4;
};

template <class T> struct Outer {
    struct Inner {
        int get()
        {
            return 1;
        }
    };
    struct Later;
};
template <> struct Outer<int>::Inner {
    int get()
    {
        return 5;
    }
};
template <> struct Outer<int>::Later;
template <> struct Outer<int>::Later {
    int get()
    {
        return 6;
    }
};

int main()
{
    if (N::Kind<long>::value != 1 || N::Kind<int>::value != 2 ||
        N::Kind<char>::value != 3)
        return 1;
    N::Declared<int> declared;
    if (declared.four != 4)
        return 2;
    Outer<int>::Inner chosen;
    Outer<char>::Inner primary;
    Outer<int>::Later later;
    if (chosen.get() != 5 || primary.get() != 1 || later.get() != 6)
        return 3;
    return 0;
}
