/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access]/5, [class.access.base]: the injected-class-name of a base
   reached through a private base is a private member where it is named
   first: of a nested-name-specifier, and in a base-clause; clang's
   messages */
struct Base {
    static int shared;
    struct Inner {};
};

struct Middle : private Base {
    friend struct Friend;
    int Base::*own()
    {
        return nullptr;
    }
};

struct Friend : Middle {
    int Base::*allowed()
    {
        return nullptr;
    }
};

struct Below : Middle {
    int Base::*pointer;
    Base::Inner inner;
    struct Derived : Base {};
    int read()
    {
        return Base::shared;
    }
    ::Base::Inner named_globally;
};
