/* cxx-run-flags: -std=c++98 */
/* [over.ics.rank]: a non-const lvalue binds a constructor template's T&
   better than the deleted implicit X(const X&) (cwg535) */
class X
{
  private:
    X(const X &);

  public:
    X() {}
};
struct A {
    X x;
    int copied;
    A() : copied(0) {}
    template <class T> A(T &) : copied(1) {}
};
int main()
{
    A a1;
    A a2(a1);
    return a1.copied == 0 && a2.copied == 1 ? 0 : 1;
}
