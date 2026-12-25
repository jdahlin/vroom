/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.param]/8: a template parameter object named as (v) is a reference argument; the specializations of two objects are two functions, with two symbols (both were L_Z0E) */
struct X { int i; };
template <decltype(auto) v> int value() { return v.i; }
template <const X &v> int reference() { return v.i; }
template <X v> int both() { return value<(v)>() * 10 + reference<v>(); }
int main()
{
    if (both<X{1}>() != 11 || both<X{2}>() != 22)
        return 1;
    return value<X{3}>() - 3;
}
