/* [temp.class.spec]/1: a variable template's partial specialization whose
   declarator has ptr-operators (int *v<U*>), at namespace scope, and
   declared in a class's static data member template */
extern "C" int printf(const char *, ...);

int g[3];

template <class U> U *v = g;
template <class U> int *v<U *> = g + 2;

struct C {
    template <class U> static U D;
    template <class U> static U *D<U *>;
};

int main()
{
    printf("%d %d\n", int(v<int> - g), int(v<char *> - g));
    return 0;
}
