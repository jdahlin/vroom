/* Forms of GCC's own tests: arrays of arrays and of classes copied by a
   structured binding (cpp1z/decomp61.C, decomp68.C), casts to a cv-qualified
   class (expr/cast11.C), a conversion function that hides a virtual base's
   (lookup/conv-4.C), object.f naming a static member function
   (init/ref23.C), a pointer conversion that instantiates no class it does not
   need (inherit/pr57942.C), friend twice (parse/friend3.C). */
static int copies;
struct Counted {
    int n;
    Counted(int n = 0) : n(n)
    {
    }
    Counted(const Counted &from) : n(from.n + 100)
    {
        copies++;
    }
};
int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
auto [first, second] = grid;

struct Plain {
    int i;
};
int which(Plain &&)
{
    return 1;
}
int which(const Plain &&)
{
    return 2;
}

struct Virtual {
    operator int() const
    {
        return 1;
    }
};
struct Overrider : virtual Virtual {
    operator int() const
    {
        return 2;
    }
};
struct Dominated : Overrider, virtual Virtual {
};
int converted(const Dominated &d)
{
    return d;
}

struct Statics {
    static int f(int)
    {
        return 3;
    }
    static int f(double)
    {
        return 4;
    }
    void f(unsigned char);
} object;
int (&by_int)(int) = object.f;
int (&by_double)(double) = object.f;

template <class T> struct Invalid {
    typename T::error member;
};
int chosen(Invalid<int> *)
{
    return 1;
}
int chosen(...)
{
    return 2;
}
template <class T> struct Base {
    T member;
};
template <class T> struct Derived : Base<T> {
};
int related(Base<int> *)
{
    return 5;
}

struct Befriends {
    friend friend class Other;
};

int main()
{
    grid[0][1] = 20;
    if (first[1] != 2 || second[2] != 6 || sizeof(first) != sizeof(int[3]))
        return 1;
    auto [a, b](grid);
    grid[0][1] = 30;
    if (a[1] != 20 || b[0] != 4)
        return 2;
    Counted counted[2][2] = {{1, 2}, {3, 4}};
    auto [c, d] = counted;
    if (copies != 4 || c[1].n != 102 || d[0].n != 103)
        return 3;
    Plain plain{1};
    if (which(static_cast<const Plain>(plain)) != 2 ||
        which((const Plain)plain) != 2 || which((Plain)plain) != 1)
        return 4;
    if (converted(Dominated()) != 2)
        return 5;
    if (by_int(1) != 3 || by_double(1) != 4)
        return 6;
    if (chosen((Plain *)nullptr) != 2 || related((Derived<int> *)nullptr) != 5)
        return 7;
    return 0;
}
