// [temp.arg.nontype]/1, [dcl.type.class.deduct]/1: a template parameter of
// a deduced class type (template <StringLiteral Name>) takes the class that
// class template argument deduction gives for the argument, as for
// StringLiteral x = "graph-zone"; (V8's turboshaft
// ComponentWithZone<kGraphZoneName>).

typedef unsigned long size_t;

template <size_t N> struct StringLiteral {
    constexpr StringLiteral(const char (&s)[N])
    {
        for (size_t i = 0; i < N; i++)
            data[i] = s[i];
    }
    constexpr size_t size() const { return N - 1; }
    char data[N];
};
template <size_t N> StringLiteral(const char (&)[N]) -> StringLiteral<N>;

template <StringLiteral Name> struct Component {
    static constexpr size_t name_size() { return Name.size(); }
    static constexpr char first() { return Name.data[0]; }
};

/* the parameter object passed on: copy deduction, StringLiteral x = Name; */
template <StringLiteral Name> struct Zone {
    static constexpr char last() { return Name.data[Name.size() - 1]; }
};
template <StringLiteral Name> struct WithZone {
    using zone = Zone<Name>;
};

inline constexpr char kGraphZoneName[] = "graph-zone";
struct GraphComponent : Component<kGraphZoneName> {};
struct LiteralComponent : Component<"ab"> {};

int main()
{
    if (GraphComponent::name_size() != 10 || GraphComponent::first() != 'g')
        return 1;
    if (LiteralComponent::name_size() != 2 || LiteralComponent::first() != 'a')
        return 2;
    if (WithZone<"xyz">::zone::last() != 'z')
        return 3;
    return 0;
}
