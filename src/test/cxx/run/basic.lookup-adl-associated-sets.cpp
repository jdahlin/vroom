// [basic.lookup.argdep]/2-4: the associated classes and namespaces of the
// arguments.  A hidden friend is found only through its class; a member
// enumeration adds its enclosing class (so its hidden friends) but not that
// class's bases; a base reached twice is walked once; an inline namespace's
// functions are found through its enclosing one; a template template argument
// adds its namespace.
struct Base {
    friend int base_only(const Base &) { return 1; }
};
struct Left : virtual Base {};
struct Right : virtual Base {};
struct Diamond : Left, Right {
    enum Kind { A };
    friend int kind_of(Kind) { return 2; }
    friend int kind_of(Kind, const Diamond &) { return 3; }
};
int use_diamond_base(const Left &l) { return base_only(l); }

namespace outer {
inline namespace v1 {
struct Tag {};
int where(Tag) { return 4; }
}
int outer_fn(v1::Tag) { return 5; }
}

namespace tt {
template <class T> struct Box {};
struct Marker {};
int unbox(Marker) { return 6; }
}
template <template <class> class> struct Holder {};
namespace tt2 {
template <class T> struct Wrapper {};
struct Payload {};
int payload_fn(Payload) { return 7; }
}
template <class T> struct Pack {};

int main()
{
    Diamond d;
    if (base_only(d) != 1)
        return 1;
    if (use_diamond_base(d) != 1)
        return 2;
    if (kind_of(Diamond::A) != 2)
        return 3;
    if (kind_of(Diamond::A, d) != 3)
        return 4;
    if (kind_of(d.A, d) != 3)
        return 5;
    if (where(outer::Tag()) != 4)
        return 6;
    if (outer_fn(outer::Tag()) != 5)
        return 7;
    if (unbox(tt::Marker()) != 6)
        return 8;
    if (payload_fn(tt2::Payload()) != 7)
        return 9;
    Pack<tt2::Payload> p;
    (void)p;
    return 0;
}
