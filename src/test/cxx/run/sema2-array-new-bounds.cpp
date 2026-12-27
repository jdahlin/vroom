/* [expr.new]/6-8: the bound from the initializer;
   [dcl.fct.default]/4: a block-scope declaration's own default arguments;
   [class.dtor]/14: a base's destructor by its qualified name */
extern "C" int printf(const char *, ...);

constexpr int summed(int k)
{
    int *listed = new int[]{1, 2, k};
    int *given = new int[2]{4, k};
    int sum = listed[2] + given[0] + given[1];
    delete[] listed;
    delete[] given;
    return sum;
}
static_assert(summed(3) == 10);

template <class T> T *made(int k)
{
    return new T[]{1, 2, T(k)};
}

int g(int a, int b)
{
    return a * 10 + b;
}
int with_two()
{
    int g(int a, int b = 2);
    {
        int g(int, int = 7);
        if (g(1) != 17)
            return -1;
    }
    return g(1);
}
int with_three()
{
    int g(int a, int b = 3);
    return g(1);
}

int destroyed;
struct Base {
    int k = 5;
    ~Base()
    {
        destroyed += k;
    }
};
struct Other {
    long pad = 1;
};
struct Derived : Other, Base {
};
union Storage {
    Derived d;
    Storage() : d()
    {
    }
    ~Storage()
    {
    }
};

int main()
{
    volatile int three = 3;
    if (summed(three) != 10)
        return 1;
    long *p = made<long>(three);
    if (p[0] + p[1] + p[2] != 6)
        return 2;
    delete[] p;
    if (with_two() != 12 || with_three() != 13)
        return 3;
    Storage s;
    s.d.Base::~Base();
    if (destroyed != 5)
        return 4;
    printf("%d\n", destroyed);
    return 0;
}
