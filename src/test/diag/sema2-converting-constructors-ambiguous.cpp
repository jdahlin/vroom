/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.best]/3 of the constructors that convert an argument: Nearer
   is better than Base and neither is better than Other, in whatever order
   the three are declared */
struct Base {
};
struct Nearer : Base {
};
struct Other {
};
struct Derived : Nearer, Other {
};
struct Last {
    Last(const Base &);
    Last(const Other &);
    Last(const Nearer &);
};
struct First {
    First(const Nearer &);
    First(const Other &);
    First(const Base &);
};
void take(Last);
void f(Derived d)
{
    Last last = d;
    First first = d;
    take(d);
}
