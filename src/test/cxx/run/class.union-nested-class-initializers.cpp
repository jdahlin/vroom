/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.union.anon]/4: "At most one variant member of a union may have a
   default member initializer.": the members of a class nested in it are no
   variants of it, whether or not that class has a name */
extern "C" int printf(const char *, ...);

union Named {
    struct Nested {
        int z = 1;
        int y = 5;
    } n;
    int a = 2;
    Named()
    {
    }
};
union Unnamed {
    struct {
        int z = 3;
    } n;
    int a = 4;
    Unnamed()
    {
    }
};
/* (those of an anonymous struct are of one) */
union Inside {
    int b;
    struct {
        int first = 5, second = 6;
    };
};
/* (a user-provided constructor initializes them) */
union Constructed {
    struct Part {
        int a = 1;
        int b = 2;
    } part;
    struct {
        int c = 3;
        int d = 4;
    };
    long all;
    Constructed()
    {
    }
};

int main()
{
    if (Named().a != 2 || Named::Nested().z + Named::Nested().y != 6)
        return 1;
    if (Unnamed().a != 4)
        return 2;
    Inside i;
    if (i.first + i.second != 11)
        return 3;
    Constructed::Part p;
    Constructed c;
    printf("%d %d %d %d\n", p.a, p.b, c.c, c.d);
    return 0;
}
