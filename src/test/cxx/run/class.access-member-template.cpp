/* [class.access.spec]/1: a member class template has its
   member-declaration's access; members and friends may name a private one
   by a qualified template-id ([class.access]/4) */
class C {
    template <class T> struct P {
        static const int value = 1;
    };
    friend int g();

  public:
    template <class T> struct Q {
        static const int value = 2;
    };
    int f()
    {
        return C::P<int>::value;
    }
};
int g()
{
    return C::P<char>::value;
}
int main()
{
    C c;
    if (c.f() + g() + C::Q<int>::value != 4)
        return 1;
    return 0;
}
