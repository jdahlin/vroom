/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.conv.fct]/4, [over.match.conv], [temp.deduct.conv]: which conversion
   function is chosen: by the object's constness, the destination, the
   order of templates; one a using-declaration introduces; the temporaries
   an object converted leaves; how it ranks beside another conversion */
struct ByConst {
    operator int()
    {
        return 1;
    }
    operator int() const
    {
        return 2;
    }
};
struct Two {
    operator int() const
    {
        return 1;
    }
    operator char *() const
    {
        return nullptr;
    }
    operator double() const
    {
        return 2.5;
    }
};
struct Ordered {
    template <class T> operator T *() const
    {
        static T object = 1;
        return &object;
    }
    template <class T> operator const T *() const
    {
        static const T object = 2;
        return &object;
    }
};
struct Member {
    int v;
    template <class T> explicit operator T() const;
    operator short() const
    {
        return 3;
    }
};
template <class T> Member::operator T() const
{
    return static_cast<T>(v + 100);
}
class Hidden {
    int v = 6;

  protected:
    operator int() const
    {
        return v;
    }
};
struct Shown : Hidden {
    using Hidden::operator int;
};
int alive = 0;
struct Counted {
    int v;
    Counted(int v) : v(v)
    {
        alive++;
    }
    Counted(const Counted &other) : v(other.v)
    {
        alive++;
    }
    ~Counted()
    {
        alive--;
    }
    operator int() const
    {
        return v * 10 + alive;
    }
};
struct ToCounted {
    int v;
    operator Counted() const
    {
        return Counted(v);
    }
};
struct RefQualified {
    operator int() &
    {
        return 1;
    }
    operator int() &&
    {
        return 2;
    }
};
int take(int)
{
    return 1;
}
int take(...)
{
    return 2;
}
int rank(long)
{
    return 1;
}
int rank(Two)
{
    return 2;
}
int by_reference(const Counted &c)
{
    return c.v;
}
int returned(ToCounted t)
{
    Counted c = t;
    return c;
}
template <class T, class U> T converted(const U &u)
{
    T t = u;
    return t;
}
struct Pad {
    long pad;
};
struct Number {
    int n;
    operator int() const
    {
        return n;
    }
};
struct Late : Pad, Number {
};
struct Chosen {
    int which;
    Chosen(int) : which(1)
    {
    }
    Chosen(const char *) : which(2)
    {
    }
};
int main()
{
    ByConst c;
    const ByConst k;
    int a = c;
    int b = k;
    if (a != 1 || b != 2)
        return 1;
    Two two;
    int i = two;
    double d = two;
    char *p = two;
    if (i != 1 || d != 2.5 || p)
        return 2;
    Ordered ordered;
    int *q = ordered;
    const int *r = ordered;
    if (*q != 1 || *r != 2)
        return 3;
    Member m{5};
    short s = m;
    int direct(m);
    long direct_long = static_cast<long>(m);
    if (s != 3 || direct != 105 || direct_long != 105)
        return 4;
    Shown shown;
    int h = shown;
    if (h != 6)
        return 5;
    int t = Counted(4);
    if (t != 41 || alive != 0)
        return 6;
    int seen = by_reference(ToCounted{7});
    if (seen != 7 || alive != 0)
        return 7;
    int out = returned(ToCounted{8});
    if (out != 81 || alive != 0)
        return 8;
    RefQualified rq;
    int lvalue = rq;
    int rvalue = RefQualified();
    if (lvalue != 1 || rvalue != 2)
        return 9;
    if (take(k) != 1 || rank(two) != 2)
        return 10;
    if (converted<int>(k) != 2 || converted<long>(Number{12}) != 12)
        return 11;
    Late late;
    late.pad = 1;
    late.n = 13;
    int at_offset = late;
    if (at_offset != 13)
        return 12;
    Chosen chosen(Number{1});
    if (chosen.which != 1)
        return 13;
    int narrowed = 0;
    do
        narrowed++;
    while (Number{narrowed < 3});
    if (narrowed != 3)
        return 14;
    return 0;
}
