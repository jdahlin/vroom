/* cxx-run-flags: -std=c++20 */
// [ext:gnu_attributes] those after a member class's closing brace are the
// class's, with no declarator following.
struct E {
    struct H {
        char c;
        int a;
    } __attribute__((packed, aligned(1)));
    struct G {
        char c;
        int a;
    } __attribute__((packed));
    int f(H *h) { return h->a; }
};
static_assert(sizeof(E::H) == 5 && sizeof(E::G) == 5 && sizeof(E) == 1);

int main()
{
    E::H h{1, 2};
    return E().f(&h) != 2;
}
