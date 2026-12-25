// [class.access.base]/5: "The access to a member is affected by the class in
// which the member is named": B::f in a class derived from one with a private
// using-declaration of f is B's.
struct B {
    int f(int n) { return n; }
    static int g() { return 20; }
    int v = 300;
    template <class T> int t(T) { return 4000; }

  protected:
    int p(int n) { return n; }
};
class D : public B {
    using B::f;
    using B::g;
    using B::p;
    using B::t;
    using B::v;
};
struct DD : D {
    int h() { return B::f(1) + B::g() + B::v + B::t(1) + B::p(50000); }
    int by_this()
    {
        return this->B::f(1) + this->B::g() + this->B::v + this->B::t(1) +
               this->B::p(50000);
    }
};

int main()
{
    DD d;
    return d.h() != 54321 || d.by_this() != 54321 || d.B::f(2) != 2 ||
           d.B::v != 300;
}
