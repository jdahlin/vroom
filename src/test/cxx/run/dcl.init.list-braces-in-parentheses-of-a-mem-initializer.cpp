/* [over.ics.list]/7, [dcl.init.list]/3: u({a}) of a class with a converting
   constructor template and a trivial move constructor.  The move is elided:
   the object built from the list is the member, the base or, in a delegating
   constructor, the object itself.  It was built as a temporary that nothing
   copied, so std::variant's u({a}) left the member unwritten (WebKit's
   LikelyDenseUnsignedIntegerSet::iterator) */
extern "C" int printf(const char *, ...);

struct Source {
    const int *place;
    long count;
};
int place;

struct Converted {
    long tag;
    Source source;
    template <class T>
        requires(!__is_same(T, Converted))
    Converted(T &&from) : tag(7), source(from)
    {
    }
    Converted(const Converted &) = default;
    Converted(Converted &&) = default;
    template <class T> Converted(T from, int) : Converted({from}) {}
};
static bool right(const Converted &c)
{
    return c.tag == 7 && c.source.place == &place && c.source.count == 5;
}

struct Member {
    int before = 1;
    Converted value;
    int after = 2;
    Member(Source s) : value({s}) {}
};
template <class T> struct Templated {
    T value;
    Templated(Source s) : value({s}) {}
};
struct Base : Converted {
    int after = 2;
    Base(Source s) : Converted({s}) {}
};
struct Elements {
    Converted values[2];
    Elements(Source s) : values{Converted({s}), {s}} {}
};

int main()
{
    Source s = {&place, 5};
    Member member(s);
    printf("member %d %d %d\n", right(member.value), member.before,
           member.after);
    printf("template %d\n", right(Templated<Converted>(s).value));
    Base base(s);
    printf("base %d %d\n", right(base), base.after);
    printf("delegating %d\n", right(Converted(s, 0)));
    Elements elements(s);
    printf("elements %d %d\n", right(elements.values[0]),
           right(elements.values[1]));
    Converted local({s});
    Converted *allocated = new Converted({s});
    printf("local %d new %d\n", right(local), right(*allocated));
    delete allocated;
    return 0;
}
