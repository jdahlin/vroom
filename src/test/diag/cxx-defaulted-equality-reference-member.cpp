/* diag-flags: -std=c++20 */
/* [class.compare.default]/2: a defaulted == of a class with a reference
   member (or variant members) is deleted; using it is ill-formed */
struct R
{
    int &r;
    bool operator==(const R &) const = default;
};
bool same(const R &a) { return a == a; }
