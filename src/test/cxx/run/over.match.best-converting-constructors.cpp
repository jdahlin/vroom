// [over.match.best]/2 orders the constructors that convert an argument
// ([over.match.copy]) as it orders any functions.  [impl.clang]: one that
// takes a string literal as char * is worse than any other viable one.
struct Text {
    int taken;
    Text(char *) : taken(1)
    {
    }
    Text(const void *) : taken(0)
    {
    }
};

struct Base {
};
struct Nearer : Base {
};
struct Derived : Nearer {
};
struct Made {
    int taken;
    Made(const Base &) : taken(1)
    {
    }
    Made(const Nearer &) : taken(0)
    {
    }
};

/* a using-declaration and the namespace it names, both associated: one
   function, a candidate once */
namespace one
{
struct A {
};
int found(A)
{
    return 0;
}
} // namespace one
namespace two
{
struct B {
};
using one::found;
} // namespace two
template <class T, class U> struct Both : T {
};

int main()
{
    Text text = "x";
    Derived derived;
    Made made = derived;
    return text.taken + made.taken + found(Both<one::A, two::B>());
}
