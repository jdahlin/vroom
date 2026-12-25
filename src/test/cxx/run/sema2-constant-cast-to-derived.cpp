/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.static.cast]/11 in a constant expression: the object cast to the
   derived class may be a member or an element of the complete object */
struct B {
    int n = 0;
    constexpr int get();
};
struct D : B {
    int args = 3;
};
constexpr int B::get()
{
    return static_cast<D *>(this)->args;
}
struct Member {
    int k = 0;
    D d;
};
struct Nested {
    Member inner[2];
};
struct Held : B {
    D d;
};
constexpr int of_member()
{
    Member m;
    return m.d.get();
}
constexpr int of_element()
{
    Nested n;
    return n.inner[1].d.get();
}
constexpr int of_member_beside_base()
{
    Held h;
    return h.d.get();
}
static_assert(of_member() == 3);
static_assert(of_element() == 3);
static_assert(of_member_beside_base() == 3);
int main()
{
    return of_member() + of_element() + of_member_beside_base() != 9;
}
