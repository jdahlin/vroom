/* [conv.mem]/2, [expr.eq]/4: a pointer to a member function of a base
   converted to one of the derived class compares, in a constant
   expression, with the derived class's own (llvm's AllocatorBase CRTP
   check) */
struct base {
    int allocate() { return 1; }
};
struct derived : base {
    int allocate() { return 2; }
    int other() { return 3; }
};
static_assert(static_cast<int (derived::*)()>(&base::allocate) !=
                  &derived::allocate,
              "");
static_assert(static_cast<int (base::*)()>(
                  static_cast<int (derived::*)()>(&base::allocate)) ==
                  &base::allocate,
              "");
int main()
{
    derived d;
    int (derived::*p)() = &base::allocate;
    return (d.*p)() + d.other() == 4 ? 0 : 1;
}
