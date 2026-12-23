/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access.base]/6, [class.mfct.non-static]/3: X::m of a non-static
   member of a base X is (*this).X::m, so `this` converts to X through an
   accessible path; clang's messages */
struct Base {
    int open;

  protected:
    int kept;
};

struct Direct : Base {
    int read()
    {
        return ::Base::kept + ::Base::open + sizeof(Base::kept);
    }
};

struct Hidden : private Base {
    int read()
    {
        return ::Base::kept; /* its own private base */
    }
};

struct Below : Hidden {
    int protected_member()
    {
        return ::Base::kept;
    }
    int public_member()
    {
        return ::Base::open;
    }
    int unevaluated()
    {
        return sizeof(::Base::open);
    }
};
