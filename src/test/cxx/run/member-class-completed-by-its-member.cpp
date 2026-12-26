/* [temp.inst]/2: the instantiation of a member function that names a static data member of a member class, which nothing
   has needed complete before, completes it */
struct Text {
    const char *at;
    constexpr Text(const char *at) : at(at) {}
};
constexpr Text text(const char *s)
{
    return Text(s);
}
constexpr unsigned hash(Text t)
{
    return static_cast<unsigned>(t.at[0]);
}
template <class C> struct Compared {
    struct Info {
        struct Tag {
            static constexpr auto name = text("a");
        };
    };
    bool is(Text t) { return t.at[0] == Info::Tag::name.at[0]; }
};
template <class C> struct Captured {
    struct Info {
        struct Tag {
            static constexpr auto name = text("b");
        };
    };
    bool is(Text t)
    {
        auto same = [&](auto x) {
            switch (x) {
            case hash(Info::Tag::name):
                return hash(t) == x;
            }
            return false;
        };
        return same(98u);
    }
};
int main()
{
    return !Compared<int>().is("a") || Compared<char>().is("b") || !Captured<int>().is("b") || Captured<int>().is("a");
}
