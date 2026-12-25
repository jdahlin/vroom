/* [dcl.init.aggr]/5: an empty base's constructor template runs for each object */
//% flags -std=c++20
int ran;
struct Counts {
    template <class U = int> Counts() { ran++; }
};
struct Of : Counts { int k; };
struct Holds { int i; Of of; };
int main()
{
    Of one{};
    Of several[2]{};
    Holds holds{1};
    return ran - 4 + one.k + several[1].k + holds.of.k;
}
