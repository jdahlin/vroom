// [ext:gnu_flexible_array], [ext:gnu_zero_length_array]: a trailing array
// of a class with constructors: the class's implicit and user-provided
// special members construct and copy none of its elements (V8's
// FLEXIBLE_ARRAY_MEMBER)
int made;

struct Element {
    int v;
    Element()
    {
        made++;
    }
    Element(const Element &o) : v(o.v)
    {
        made++;
    }
};

struct Flexible {
    int n;
    Flexible() : n(2) {}
    Element elements[];
};

struct Zero {
    int n = 3;
    Element elements[0];
};

struct Header {
    Element first;
    Element rest[];
};

int main()
{
    {
        Flexible a;
        Zero z;
        Flexible b = a;
        Zero y = z;
        b = a;
        if (b.n != 2 || y.n != 3 || made != 0)
            return 1;
    }
    Header h;
    Header i = h;
    if (made != 2 || sizeof(Header) != sizeof(Element) ||
        sizeof(Flexible) != sizeof(int))
        return 2;
    (void)i;
    return 0;
}
