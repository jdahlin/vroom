//% flags -Wall -Werror=reorder
//% tags formats
/* The analysis's messages go through the diagnostics engine like the
   preprocessor's: the source line, the group with -Werror's mark, the notes
   as an error's children, and every format. */
struct Pair {
    int first;
    int second;
    Pair() : second(1), first(2) {}
};
template <class T> int member(T t)
{
    return t.missing;
}
int used = member(Pair());
#define USE(object) (object).nothing
int expanded(Pair p)
{
    return USE(p) + undeclared;
}
