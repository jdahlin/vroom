/* [class.copy.assign] before C++11: a class whose implicit copy assignment
   could not be defined (a reference member, a subobject whose operator= is
   private) is well-formed while nothing assigns it */
/* cxx-run-flags: -std=c++98 */
extern "C" int printf(const char *, ...);

class A
{
    A &operator=(const A &);

public:
    int v;
};

class Holds
{
public:
    A a;
};

struct Ref {
    int &r;
    Ref(int &x) : r(x) {}
};

int main()
{
    Holds h;
    h.a.v = 3;
    Holds copy(h);
    int i = 4;
    Ref r(i);
    Ref s(r);
    printf("%d %d\n", copy.a.v, s.r);
    return 0;
}
