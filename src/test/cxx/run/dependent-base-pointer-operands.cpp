/* cxx-run-flags: -std=c++20 */
/* [temp.dep.expr]/2, [temp.nondep]: `this` and a pointer to a class its dependent bases may
   derive from are compared and joined at the instantiation */
struct Node { int tag = 1; };
template <class Base> struct Link : Base {
    bool is(const Node *n) const { return this == n && n == this && !(this != n); }
    const Node *either(bool own, const Node *n) const { return own ? this : n; }
};
int main()
{
    Link<Node> link;
    Node other;
    return !(link.is(&link) && !link.is(&other) && link.either(true, &other) == &link &&
             link.either(false, &other) == &other);
}
