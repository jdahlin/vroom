/* diag-vpp-flags: -std=c++20 */
/* [temp.inst]/4, [dcl.spec.auto]/12: a member with a deduced return type
   that is used is instantiated, and what its body wants is reported */
template <class It> auto make(It i)
{
    break; return i;
}
template <class It> struct range {
    auto rbegin() const
    {
        return make(e_);
    }
    It e_;
};
int main()
{
    range<int> r{};
    r.rbegin();
}
