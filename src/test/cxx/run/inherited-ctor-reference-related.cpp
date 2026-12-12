// [over.match.funcs]/8: an inherited constructor taking a reference to a
// class related to the derived class is not a candidate for one argument.
struct a {
    a() = default;
    a(const a &) = delete;
    a(struct c &&) = delete;
};
struct c : a {
    using a::a;
    c() {}
    c(const c &) {}
};
int main()
{
    c p;
    c q(static_cast<c &&>(p));
    return 0;
}
