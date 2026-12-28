/* diag-vxx-flags: -std=c++20 -ferror-limit=2 */
// [impl.clang] -ferror-limit=2: two errors and the fatal one, though each of
// the definitions instantiated at the unit's end has an error of its own
template <class T> int wrong(T x)
{
    return x.missing;
}
int sum()
{
    return wrong(1) + wrong(2u) + wrong('3') + wrong(4.0);
}
