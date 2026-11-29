// [over.match.oper]/9, [impl.clang]: a rewritten operator== may return an
// integer or unscoped enumeration (V8's torque SourceId); != converts it to
// bool, a reversed == keeps it; in a requirement it is invalid.
enum answer { no, yes = 4 };
struct id {
    int v;
    int operator==(const id &o) const { return 2 * (v == o.v); }
};
struct tag {
    int v;
    answer operator==(int o) const
    {
        if (v == o)
            return yes;
        return no;
    }
};
template <class T>
concept unequal = requires(const T &a, const T &b) { a != b; };
static_assert(!unequal<id>);
int main()
{
    id a{1}, b{2};
    if (a != a || !(a != b))
        return 1;
    if (static_cast<int>(a != b) != 1)
        return 2;
    tag t{3};
    if (3 != t || !(4 != t))
        return 3;
    if ((3 == t) != 4)
        return 4;
    return 0;
}
