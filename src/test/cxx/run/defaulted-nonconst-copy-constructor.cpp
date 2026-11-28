/* cxx-run-flags: -std=c++20 */
// [dcl.fct.def.default]/2: X(X&) = default, beside a deleted X(const X&):
// a non-const lvalue is copied member by member.
struct MutableCopy {
    int val;
    bool flag = false;
    MutableCopy() = default;
    constexpr MutableCopy(int v) : val(v) {}
    MutableCopy(MutableCopy &) = default;
    MutableCopy(const MutableCopy &) = delete;
};

struct Holder {
    MutableCopy inner;
    Holder(MutableCopy &m) : inner(m) {}
};

int main()
{
    MutableCopy a(5);
    a.flag = true;
    MutableCopy b(a);
    if (b.val != 5 || !b.flag)
        return 1;
    Holder h(a);
    if (h.inner.val != 5)
        return 2;
    return 0;
}
