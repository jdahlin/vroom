/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.copy.ctor]/1, /2, [basic.types]/10.5.2: a constructor whose other
   parameters have default arguments, or follows them with an ellipsis, is a
   copy or move constructor, which makes no class a literal type, inherited
   or not; a constructor template is never one */
struct Defaulted {
    Defaulted(int);
    constexpr Defaulted(const Defaulted &, int = 0, int = 1)
    {
    }
};
struct Moving {
    Moving(int);
    constexpr Moving(volatile Moving &&, int = 0)
    {
    }
};
struct Ellipsis {
    Ellipsis(int);
    constexpr Ellipsis(const Ellipsis &, ...)
    {
    }
};
struct Base {
    Base(long);
    constexpr Base(const Base &, int = 0)
    {
    }
};
struct Inherits : Base {
    using Base::Base;
    Inherits(int);
};
struct Required {
    Required(int);
    constexpr Required(const Required &, int)
    {
    }
};
struct Template {
    Template(int);
    template <class T = int> constexpr Template(const Template &, T = 0)
    {
    }
};
static_assert(!__is_literal_type(Defaulted));
static_assert(!__is_literal_type(Moving));
static_assert(!__is_literal_type(Ellipsis));
static_assert(!__is_literal_type(Inherits));
static_assert(__is_literal_type(Required));
static_assert(__is_literal_type(Template));

/* (one with an ellipsis is called to copy) */
struct Counted {
    int copies;
    Counted() : copies(0)
    {
    }
    Counted(const Counted &other, ...) : copies(other.copies + 1)
    {
    }
};
static_assert(!__is_trivially_copyable(Counted));

int main()
{
    Counted first;
    Counted second = first;
    Counted third(second);
    return third.copies != 2;
}
