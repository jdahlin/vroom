/* cxx-run-flags: -std=c++11 */
/* [expr.static.cast]/3 (CWG 1295): a bit-field cast to an rvalue reference
   to its own type is an xvalue referring to the bit-field */
struct X { unsigned bitfield : 4; };
X x = {5};
int main()
{
    unsigned const &r2 = static_cast<unsigned &&>(x.bitfield);
    unsigned v = static_cast<unsigned &&>(x.bitfield);
    if (r2 != 5 || v != 5)
        return 1;
    return 0;
}
