/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* valid: nothing here needs the destructor of Pointer<Incomplete>, which has an error */
struct Incomplete;
template <class T> struct Pointer {
    T *p;
    ~Pointer() { p->unref(); }
};

/* [expr.new]: a new-expression destroys no object, and a constructor that is only declared makes the
   subobjects where it is defined */
struct Declared {
    Declared();
    template <class T> explicit Declared(T);
    Pointer<Incomplete> member;
};
template <class T> void news()
{
    new Declared;
    new Declared();
    new Declared(1);
}
void instantiates_news() { news<int>(); }

/* [class.dtor]/15: a parameter is destroyed by the calls, not by the default argument's declaration */
struct Aggregate {
    Pointer<Incomplete> member;
};
void by_default(Aggregate = {});
template <class T> void by_default_too(T, Aggregate = {});
struct Member {
    void function(Aggregate = {});
    explicit Member(Aggregate = {});
};
