/* What a template's definition knows of a member it names:
   [temp.names]/4: a cast to a known class type needs no `template` before
   the member template's name, whatever its operand;
   [basic.lookup.argdep]/3: a class member's name in parentheses, (f)(), is
   called as without them;
   [basic.scope.block]: a call before a block's declaration of the member's
   name is the member's. */
struct Base {
    int seven = 7;
    template <class T> T get(int i) const
    {
        return static_cast<T>(seven + i);
    }
};
template <class T> struct Derived : Base {
};
/* (one of the overloads found is a template) */
struct Overloaded {
    int get()
    {
        return 1;
    }
    template <class T> T get()
    {
        return 2;
    }
};
template <class X> int overloads(X &x)
{
    return static_cast<Overloaded &>(x).get<int>() * 10 +
           static_cast<Overloaded &>(x).get();
}
template <class T> int casts(const Derived<T> &d)
{
    int sum = reinterpret_cast<const Base &>(d).get<int>(1);
    sum += static_cast<const Base &>(d).get<int>(2);
    sum += ((const Base &)d).get<int>(3);
    sum += reinterpret_cast<const Base *>(&d)->get<int>(4);
    return sum + static_cast<const Base &>(d).template get<int>(5);
}

template <class I> struct Limits {
    I(max)() const
    {
        return top;
    }
    I(max)(I at_most) const
    {
        return top < at_most ? top : at_most;
    }
    static I(min)()
    {
        return 1;
    }
    template <class G> I of(G &g) const;
    I sum() const
    {
        return (max)() + ((max))(3) + (min)() + (this->max)();
    }
    I top;
};
template <class I> template <class G> I Limits<I>::of(G &g) const
{
    return g > (max)() ? (max)() : (max)(g);
}

template <class I> struct Parser {
    int kind() const
    {
        return 4;
    }
    int scope(int add) const
    {
        return 10 + add;
    }
    int parse() const
    {
        int result = kind() + scope(kind());
        int kind = 1;
        {
            int inner = scope(kind);
            int scope = 100;
            result += inner + scope;
        }
        return result + kind;
    }
};

/* (nor is a using-declaration or a function declared after the call seen by
   it) */
namespace other {
int kind(long)
{
    return 50;
}
} // namespace other
int scope(int add)
{
    return 60 + add;
}
template <class I> struct Later {
    int kind(I) const
    {
        return 4;
    }
    int scope(I add) const
    {
        return 10 + add;
    }
    int uses(I i) const
    {
        int result = kind(i);
        using other::kind;
        return result + kind(1L);
    }
    int declares(I i) const
    {
        int result = scope(i);
        int scope(int);
        return result + scope(1);
    }
};

int main()
{
    Overloaded overloaded;
    if (overloads(overloaded) != 21)
        return 7;
    if (Later<int>().uses(1) != 4 + 50)
        return 5;
    if (Later<int>().declares(1) != 11 + 61)
        return 6;
    if (casts(Derived<char>()) != 5 * 7 + 15)
        return 1;
    Limits<int> limits{9};
    int low = 5;
    int high = 50;
    if (limits.of(low) != 5 || limits.of(high) != 9)
        return 2;
    if (limits.sum() != 9 + 3 + 1 + 9)
        return 3;
    if (Parser<int>().parse() != 4 + 14 + 11 + 100 + 1)
        return 4;
    return 0;
}
