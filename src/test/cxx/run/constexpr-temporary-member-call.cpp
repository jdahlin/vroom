/* [dcl.constexpr]/10, [class.temporary]/2: a member function called on a
   temporary in a constexpr initializer at namespace and class scope, the
   function inherited from an empty base (Highway's
   static constexpr size_t kLPK = Traits().LanesPerKey()) */
struct shared {
    constexpr int lanes() const { return 2; }
};
struct traits : shared {};
struct own {
    constexpr int lanes() const { return 3; }
};
template <class T> struct verifier {
    static constexpr int lanes_per_key = T().lanes();
};
constexpr int inherited = traits().lanes();
constexpr int direct = own().lanes();
constexpr double scaled = own().lanes() * 1.5;
int main()
{
    if (verifier<traits>::lanes_per_key != 2 || verifier<own>::lanes_per_key != 3)
        return 1;
    if (inherited != 2 || direct != 3 || scaled != 4.5)
        return 2;
    return 0;
}
