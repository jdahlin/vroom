/* [namespace.udecl]/15, [temp.mem]/2: a using-declaration introducing a base
   class's member function(s) after a member function template of the same name
   in the derived class. */
extern "C" int printf(const char *, ...);

struct Base {
    int extract(int x) { return x + 10; }
    int extract(int x, int y) { return x + y + 20; }
};

struct Derived : Base {
    template <class T>
    int extract(T *p) { return *p + 100; }
    using Base::extract;

    int call_both(int *p) { return extract(*p) + extract(p); }
};

int main()
{
    Derived d;
    int v = 5;
    printf("%d %d %d %d\n", d.extract(3), d.extract(3, 4), d.extract(&v),
           d.call_both(&v));
}
