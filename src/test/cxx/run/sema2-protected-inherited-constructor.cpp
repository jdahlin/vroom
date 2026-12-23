/* cxx-run-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/19, [class.protected]/1: a protected constructor a class
   inherits, through one base or two, is called by its members */
struct Base {
    int kept;

  protected:
    Base(int x) : kept(x)
    {
    }
};

struct Middle : Base {
  protected:
    using Base::Base;
};

struct Derived : Middle {
    using Middle::Middle;
    static int make()
    {
        return Derived(3).kept;
    }
};

struct Direct : Base {
    using Base::Base;
    static int make()
    {
        return Direct(4).kept;
    }
};

int main()
{
    return Derived::make() + Direct::make() - 7;
}
