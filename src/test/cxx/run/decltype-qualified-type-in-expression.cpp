/* cxx-run-flags: -std=c++20 */
/* [expr.type.conv], [expr.prim.id.qual]: decltype(e)::T{} makes an object of a member class: no brace follows an
   id-expression */
struct Member {
    struct Tag {
        int v = 3;
    };
    template <class T> struct Of {
        T t;
    };
    int n;
    Member(int &i, Tag t) : n(i + t.v) {}
};
static int taken(Member::Tag t) { return t.v; }
struct Class {
    Class(int &i) : one(1), member(i, decltype(member)::Tag{}) {}
    int one;
    Member member;
};
template <class M> struct Dependent {
    Dependent(int &i) : member(i, typename decltype(member)::Tag{}) {}
    M member;
};
int main()
{
    int i = 4;
    Class c(i);
    Dependent<Member> d(i);
    auto tag = decltype(d.member)::Tag{5};
    auto of = decltype(c.member)::Of<int>{6};
    return c.member.n != 7 || d.member.n != 7 || taken(decltype(c.member)::Tag{8}) != 8 || tag.v != 5 || of.t != 6;
}
