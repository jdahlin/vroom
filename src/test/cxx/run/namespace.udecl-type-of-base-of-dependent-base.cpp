/* [namespace.udecl]/3, [temp.res]/8: a using-declarator of a class that is a
   base only through a dependent one names that class's members: a type among
   them is a type in the template, without typename. */
struct Root {
    using Number = int;
    struct Nested {
        struct Deeper {
            int held = 6;
        };
    };
    enum Kind { First, Second };
    static int count;
    int data;
};
int Root::count = 4;
struct Middle : Root {
};

template <class T> struct Derived : T {
    using Root::count;
    using Root::data;
    using Root::Kind;
    using Root::Nested;
    using Root::Number;
    Number number = 1;
    Kind kind = Root::Second;
    typename Nested::Deeper deeper;
    Number sum(Number more)
    {
        using Again = Number;
        data = 2;
        return Again(number + int(kind) + deeper.held + count + data + more);
    }
};

int main()
{
    return Derived<Middle>().sum(3) == 17 ? 0 : 1;
}
