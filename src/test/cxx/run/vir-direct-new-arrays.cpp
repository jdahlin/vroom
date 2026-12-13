// The direct builder's new and delete of arrays with cookies, value and list
// initialization, and delete through a virtual destructor.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

int made = 0;
struct Element {
    int v;
    Element() noexcept : v(++made) {}
    Element(int x) noexcept : v(x) {}
    ~Element() { printf("~%d ", v); }
};
struct Plain {
    int v = 7;
};
struct Base {
    virtual ~Base() { printf("~Base "); }
};
struct Derived : Base {
    long x[3] = {1, 2, 3};
    ~Derived() override { printf("~Derived "); }
};

Element *elements(int n) { return new Element[n]; }
int *zeroed(long n) { return new int[n](); }
int *listed() { return new int[5]{4, 5}; }
Plain *plain(unsigned n) { return new Plain[n]; }
void drop(Element *p) { delete[] p; }
void drop_base(Base *p) { delete p; }

int main()
{
    Element *e = elements(3);
    printf("%d %d %d: ", e[0].v, e[1].v, e[2].v);
    drop(e);
    drop(elements(0));
    drop(nullptr);
    printf("\n");
    int *z = zeroed(4);
    int *l = listed();
    Plain *p = plain(2);
    printf("%d %d %d %d %d %d %d\n", z[0], z[3], l[0], l[1], l[2], l[4], p[1].v);
    delete[] z;
    delete[] l;
    delete[] p;
    Element *two = new Element[2]{8, 9};
    delete[] two;
    drop_base(new Derived);
    drop_base(nullptr);
    printf("\n");
}
